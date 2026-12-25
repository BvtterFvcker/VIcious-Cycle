// zlib streams and their checksums, our own code (cpp\hle\zlib.h).
//
// The inflate reads a 64-bit bit buffer refilled eight bytes at a time and
// decodes each Huffman code through one table look-up (codes longer than
// the table's first level through a second one). An entry holds everything a
// code asks for: a literal, or a length or distance whose extra bits are taken
// in the same step. While the
// input and the room both have a margin left, a fast loop runs without
// checking either per code, its state in registers, and copies matches 16 or
// 32 bytes at a time, up to 31 past the match's end (still inside the room;
// the next codes write there). Stored, fixed and dynamic blocks; every bad
// code, bad distance, cut stream or write past the room ends it with none,
// as zlib's own inflate would end with an error. The Adler-32 takes 32 bytes
// a step (AVX2), the CRC-32 64 (carry-less multiply).
#include "hle/zlib.h"

#include <immintrin.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace vicious::hle::zlib {
namespace {

// ---- CRC-32, eight bytes a step -------------------------------------------

struct CrcTables {
    uint32_t t[8][256];
};

const CrcTables& crc_tables() {
    static const CrcTables tables = [] {
        CrcTables c{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t v = i;
            for (int k = 0; k < 8; ++k) v = (v >> 1) ^ (0xEDB88320u & (0u - (v & 1)));
            c.t[0][i] = v;
        }
        for (uint32_t i = 0; i < 256; ++i)
            for (int s = 1; s < 8; ++s) c.t[s][i] = (c.t[s - 1][i] >> 8) ^ c.t[0][c.t[s - 1][i] & 0xFF];
        return c;
    }();
    return tables;
}

// ---- Huffman tables ---------------------------------------------------------

constexpr int kMaxBits = 15;
// First-level bits of each table: literal/length, distance, code length.
constexpr int kLitBits = 11;
constexpr int kDistBits = 8;
constexpr int kCodeBits = 7;
// Room for the first level and every second-level table a set may need.
constexpr size_t kLitRoom = (size_t(1) << kLitBits) + 288 * (size_t(1) << (kMaxBits - kLitBits));
constexpr size_t kDistRoom = (size_t(1) << kDistBits) + 32 * (size_t(1) << (kMaxBits - kDistBits));
constexpr size_t kCodeRoom = size_t(1) << kCodeBits;

// An entry: value << 16 | flags | code bits << 8 | bits. `bits` is what the
// code takes from the buffer at this level, its extra bits with it; `code
// bits` how many of them come before the extra ones. `value` is the literal,
// the base of a length or distance, the code length symbol, or where the
// second-level table starts (its bits then in `code bits`).
constexpr uint32_t kLiteral = 1u << 12;  // a literal, or a code length symbol
constexpr uint32_t kOdd = 1u << 13;      // neither a literal nor a base: the three below
constexpr uint32_t kNext = 1u << 14;     // a second-level table
constexpr uint32_t kEnd = 1u << 15;      // the block's end
constexpr uint32_t kBadEntry = kOdd;     // neither: a code the set does not have

constexpr uint32_t value_of(uint32_t e) { return e >> 16; }
constexpr uint32_t code_bits(uint32_t e) { return (e >> 8) & 0xF; }
constexpr uint32_t bits_of(uint32_t e) { return e & 0xFF; }
constexpr uint64_t low_bits(uint64_t v, uint32_t n) { return v & ((uint64_t(1) << n) - 1); }

// Each symbol's entry without its code's length, which `build` adds (to
// `bits` and `code bits` alike). Literal/length symbols 286 and 287 and
// distance symbols 30 and 31 have codes in the fixed set but may not occur.
struct Symbols {
    uint32_t lit[288] = {}, dist[32] = {}, lengths[19] = {};
};
constexpr Symbols kSymbols = [] {
    constexpr uint16_t len_base[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                       31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    constexpr uint8_t len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                       2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    constexpr uint16_t dist_base[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,  25,
                                        33,   49,   65,   97,   129,  193,   257,   385,   513, 769,
                                        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    Symbols s;
    for (uint32_t i = 0; i < 256; ++i) s.lit[i] = i << 16 | kLiteral;
    s.lit[256] = kOdd | kEnd;
    for (uint32_t i = 0; i < 29; ++i) s.lit[257 + i] = uint32_t(len_base[i]) << 16 | len_extra[i];
    s.lit[286] = s.lit[287] = kBadEntry;
    for (uint32_t i = 0; i < 30; ++i) s.dist[i] = uint32_t(dist_base[i]) << 16 | (i < 2 ? 0 : (i >> 1) - 1);
    s.dist[30] = s.dist[31] = kBadEntry;
    for (uint32_t i = 0; i < 19; ++i) s.lengths[i] = i << 16 | kLiteral;
    return s;
}();

// Which alphabet a table codes; the code-length set must be complete, a
// literal/length or distance set may be incomplete only when its one code
// is one bit long (zlib's rule), and a set of no codes at all is allowed.
enum class Set { Literals, Distances, Lengths };

// Builds `table` (room for `room` entries, `primary` first-level bits) from
// the code lengths of `n` symbols; false for a set the stream may not hold.
// Codes are given in order of length, their bits reversed as the stream
// holds them, and each length's codes are written once: the table so far is
// doubled for the next length, which repeats the shorter codes.
bool build(const uint8_t* lengths, int n, Set set, uint32_t* table, int primary, size_t room) {
    const uint32_t* symbols = set == Set::Literals    ? kSymbols.lit
                              : set == Set::Distances ? kSymbols.dist
                                                      : kSymbols.lengths;
    uint16_t count[kMaxBits + 1] = {};
    for (int s = 0; s < n; ++s) count[lengths[s]]++;
    count[0] = 0;
    int left = 1, longest = 0;
    for (int len = 1; len <= kMaxBits; ++len) {
        left = (left << 1) - count[len];
        if (left < 0) return false;
        if (count[len]) longest = len;
    }
    const uint32_t first = 1u << primary;
    if (left > 0) {
        // No code at all, or one code of one bit: its half of the table.
        if (longest > 0 && (set == Set::Lengths || longest != 1)) return false;
        for (uint32_t i = 0; i < first; ++i) table[i] = kBadEntry;
        for (int s = 0; s < n; ++s)
            if (lengths[s])
                for (uint32_t i = 0; i < first; i += 2) table[i] = symbols[s] + 0x101;
        return true;
    }
    uint16_t sorted[288];
    uint16_t at[kMaxBits + 2];
    at[1] = 0;
    for (int len = 1; len <= kMaxBits; ++len) at[len + 1] = uint16_t(at[len] + count[len]);
    for (int s = 0; s < n; ++s)
        if (lengths[s]) sorted[at[lengths[s]]++] = uint16_t(s);
    const uint16_t* symbol = sorted;
    // The next code, its first bit lowest.
    uint32_t code = 0;
    const auto next_code = [&code](int len) {
        const uint32_t zeros = code ^ ((1u << len) - 1);
        if (!zeros) return;  // (the last code there is)
        const uint32_t bit = std::bit_floor(zeros);
        code = (code & (bit - 1)) | bit;
    };
    uint32_t filled = 1;
    for (int len = 1; len <= primary; ++len) {
        std::memcpy(table + filled, table, filled * sizeof *table);
        filled <<= 1;
        for (uint32_t k = count[len]; k; --k) {
            table[code] = symbols[*symbol++] + uint32_t(len) * 0x101;
            next_code(len);
        }
    }
    if (longest <= primary) return true;
    const uint32_t sub = uint32_t(longest - primary), entries = 1u << sub;
    size_t next = first;
    uint32_t prefix = first;  // (none yet)
    uint32_t* second = nullptr;
    for (int len = primary + 1; len <= longest; ++len) {
        const uint32_t rest = uint32_t(len - primary);
        for (uint32_t k = count[len]; k; --k) {
            if ((code & (first - 1)) != prefix) {
                if (next + entries > room) return false;
                prefix = code & (first - 1);
                second = table + next;
                table[prefix] = uint32_t(next) << 16 | kOdd | kNext | sub << 8 | uint32_t(primary);
                next += entries;
            }
            const uint32_t e = symbols[*symbol++] + rest * 0x101;
            for (uint32_t j = code >> primary; j < entries; j += 1u << rest) second[j] = e;
            next_code(len);
        }
    }
    return true;
}

// ---- the bit reader -----------------------------------------------------------

struct Reader {
    const uint8_t* in;
    size_t len;
    size_t pos = 0;
    uint64_t buf = 0;
    // Whole bits in `buf`; bits above them are the next byte's or zero.
    int count = 0;
    // Zero bytes handed out past the input's end.
    size_t over = 0;

    // At least 56 bits in the buffer.
    void refill() {
        if (len - pos >= 8) {
            uint64_t v;
            std::memcpy(&v, in + pos, 8);
            buf |= v << count;
            pos += size_t(63 - count) >> 3;
            count |= 56;
            return;
        }
        while (count <= 56) {
            if (pos < len)
                buf |= uint64_t(in[pos++]) << count;
            else
                ++over;
            count += 8;
        }
    }
    uint32_t take(uint32_t n) {
        const uint32_t v = uint32_t(buf & ((uint64_t(1) << n) - 1));
        buf >>= n;
        count -= int(n);
        return v;
    }
    void drop(uint32_t n) {
        buf >>= n;
        count -= int(n);
    }
    void align() { drop(uint32_t(count & 7)); }
    // Whether a bit taken lay past the input.
    bool cut() const { return over * 8 > size_t(count); }
};

uint32_t decode(Reader& r, const uint32_t* table, int primary) {
    uint32_t e = table[low_bits(r.buf, uint32_t(primary))];
    if ((e & (kLiteral | kNext)) == kNext) {
        r.drop(uint32_t(primary));
        e = table[value_of(e) + low_bits(r.buf, code_bits(e))];
    }
    return e;
}

// The length or distance of `e`, its code and extra bits taken.
size_t base_and_extra(Reader& r, uint32_t e) {
    const uint64_t v = low_bits(r.buf, bits_of(e));
    r.drop(bits_of(e));
    return value_of(e) + size_t(v >> code_bits(e));
}

struct Fixed {
    uint32_t lit[kLitRoom];
    uint32_t dist[kDistRoom];
};

const Fixed& fixed() {
    static const Fixed* f = [] {
        auto* t = new Fixed;
        uint8_t l[288];
        for (int s = 0; s < 288; ++s) l[s] = s < 144 ? 8 : s < 256 ? 9 : s < 280 ? 7 : 8;
        build(l, 288, Set::Literals, t->lit, kLitBits, kLitRoom);
        uint8_t d[32];
        std::memset(d, 5, sizeof d);
        build(d, 32, Set::Distances, t->dist, kDistBits, kDistRoom);
        return t;
    }();
    return *f;
}

// A match: `length` bytes from `back` bytes before `to`. Whole words where
// the source is at least a word behind, the last one ending at the match's
// end; nothing is written past it.
inline void copy_match(uint8_t* to, size_t back, size_t length) {
    const uint8_t* from = to - back;
    if (back >= 8) {
        if (length >= 8) {
            size_t i = 0;
            for (; i + 8 <= length; i += 8) {
                uint64_t v;
                std::memcpy(&v, from + i, 8);
                std::memcpy(to + i, &v, 8);
            }
            if (i < length) {
                uint64_t v;
                std::memcpy(&v, from + length - 8, 8);
                std::memcpy(to + length - 8, &v, 8);
            }
        } else if (length >= 4) {
            uint32_t v, w;
            std::memcpy(&v, from, 4);
            std::memcpy(&w, from + length - 4, 4);
            std::memcpy(to, &v, 4);
            std::memcpy(to + length - 4, &w, 4);
        } else {
            for (size_t i = 0; i < length; ++i) to[i] = from[i];
        }
    } else if (back == 1) {
        std::memset(to, from[0], length);
    } else {
        for (size_t i = 0; i < length; ++i) to[i] = from[i];
    }
}

// A match as copy_match's, but up to 31 bytes past its end may be written.
// A short distance's bytes are laid out as a pattern of 16 first.
alignas(16) constexpr auto kPattern = [] {
    std::array<std::array<uint8_t, 16>, 16> p{};
    for (size_t back = 1; back < 16; ++back)
        for (size_t i = 0; i < 16; ++i) p[back][i] = uint8_t(i % back);
    return p;
}();
constexpr uint8_t kPatternStep[16] = {0, 16, 16, 15, 16, 15, 12, 14, 16, 9, 10, 11, 12, 13, 14, 15};
constexpr size_t kPast = 31;

__forceinline void copy_match_fast(uint8_t* to, size_t back, size_t length) {
    const uint8_t* from = to - back;
    if (back >= 32) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(to), _mm256_loadu_si256(reinterpret_cast<const __m256i*>(from)));
        for (size_t i = 32; i < length; i += 32)
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(to + i),
                                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(from + i)));
    } else if (back >= 16) {
        for (size_t i = 0; i < length; i += 16)
            _mm_storeu_si128(reinterpret_cast<__m128i*>(to + i),
                             _mm_loadu_si128(reinterpret_cast<const __m128i*>(from + i)));
    } else {
        // (The bytes from `to` on in this load are not part of the pattern.)
        const __m128i v = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(from)),
                                           _mm_load_si128(reinterpret_cast<const __m128i*>(kPattern[back].data())));
        const size_t step = kPatternStep[back];
        for (size_t i = 0; i < length; i += step) _mm_storeu_si128(reinterpret_cast<__m128i*>(to + i), v);
    }
}

// What one turn of the fast loop may write (four literals, or three and a
// match, and what a match's copy writes past its end), and may read (three
// refills).
constexpr size_t kFastRoom = 3 + 258 + kPast + 1;
constexpr size_t kFastInput = 24;

// A block's codes while kFastInput bytes of input and kFastRoom bytes of
// room are left: neither checked per code. True at the block's end, false
// for a bad code or distance, none once a margin runs out (the careful loop
// carries on). The reader's state lives in locals: `out` is bytes, and a
// byte written may be any object's, so members would be loaded again after
// each one.
std::optional<bool> codes_fast(Reader& r, const uint32_t* lit, const uint32_t* dist, uint8_t* const out, size_t room,
                               size_t& at) {
    if (r.len - r.pos < kFastInput || room - at < kFastRoom) return std::nullopt;
    const uint8_t* in = r.in + r.pos;
    const uint8_t* const in_last = r.in + r.len - kFastInput;
    uint8_t* to = out + at;
    uint8_t* const to_last = out + room - kFastRoom;
    uint64_t buf = r.buf;
    uint32_t count = uint32_t(r.count);
    std::optional<bool> done;
    const auto refill = [&] {
        uint64_t v;
        std::memcpy(&v, in, 8);
        buf |= v << count;
        in += (63 - count) >> 3;
        count |= 56;
    };
    const auto drop = [&](uint32_t n) {
        buf >>= n;
        count -= n;
    };
    const auto literal = [&](uint32_t e) {
        *to++ = uint8_t(value_of(e));
        drop(bits_of(e));
    };
    while (in <= in_last && to <= to_last) {
        refill();
        uint32_t e = lit[low_bits(buf, kLitBits)];
        if (e & kLiteral) {
            // 56 bits hold four literals of a look-up each, and the next look-up.
            literal(e);
            e = lit[low_bits(buf, kLitBits)];
            if (e & kLiteral) {
                literal(e);
                e = lit[low_bits(buf, kLitBits)];
                if (e & kLiteral) {
                    literal(e);
                    e = lit[low_bits(buf, kLitBits)];
                    if (e & kLiteral) {
                        literal(e);
                        continue;
                    }
                }
            }
            // A length and distance take up to 48 bits.
            refill();
        }
        if (e & kOdd) {
            if (e & kNext) {
                drop(kLitBits);
                e = lit[value_of(e) + low_bits(buf, code_bits(e))];
                if (e & kLiteral) {
                    literal(e);
                    continue;
                }
            }
            if (e & kOdd) {
                drop(bits_of(e));
                done = (e & kEnd) != 0;
                break;
            }
        }
        uint64_t taken = low_bits(buf, bits_of(e));
        drop(bits_of(e));
        const size_t length = value_of(e) + size_t(taken >> code_bits(e));
        e = dist[low_bits(buf, kDistBits)];
        if (e & kOdd) {
            if (e & kNext) {
                drop(kDistBits);
                e = dist[value_of(e) + low_bits(buf, code_bits(e))];
            }
            if (e & kOdd) {
                done = false;
                break;
            }
        }
        taken = low_bits(buf, bits_of(e));
        drop(bits_of(e));
        const size_t back = value_of(e) + size_t(taken >> code_bits(e));
        if (back > size_t(to - out)) {
            done = false;
            break;
        }
        copy_match_fast(to, back, length);
        to += length;
    }
    r.pos = size_t(in - r.in);
    r.buf = buf;
    r.count = int(count);
    at = size_t(to - out);
    return done;
}

// One block's codes into `out`; false for a bad code or distance, or a
// write past the room.
bool codes(Reader& r, const uint32_t* lit, const uint32_t* dist, uint8_t* out, size_t room, size_t& at) {
    if (const std::optional<bool> done = codes_fast(r, lit, dist, out, room, at)) return *done;
    for (;;) {
        // One length and distance take at most 48 bits.
        if (r.count < 48) r.refill();
        uint32_t e = decode(r, lit, kLitBits);
        if (e & kLiteral) {
            if (at >= room) return false;
            out[at++] = uint8_t(value_of(e));
            r.drop(bits_of(e));
            continue;
        }
        if (e & kOdd) {
            r.drop(bits_of(e));
            return (e & kEnd) != 0;
        }
        const size_t length = base_and_extra(r, e);
        e = decode(r, dist, kDistBits);
        if (e & kOdd) return false;
        const size_t back = base_and_extra(r, e);
        if (back > at || length > room - at) return false;
        copy_match(out + at, back, length);
        at += length;
    }
}

// The deflate blocks read from `r` into `out` (room for `room` bytes): the
// bytes written once the last block has ended; none for a bad code or
// distance, a cut stream or a write past the room.
std::optional<size_t> blocks(Reader& r, uint8_t* out, size_t room) {
    size_t at = 0;
    // A dynamic block's tables, on the heap: they are large for a stack.
    struct Dynamic {
        uint32_t lit[kLitRoom];
        uint32_t dist[kDistRoom];
        uint32_t lengths[kCodeRoom];
    };
    thread_local Dynamic* dynamic = new Dynamic;
    for (;;) {
        if (r.count < 3) r.refill();
        const uint32_t last = r.take(1);
        const uint32_t type = r.take(2);
        if (type == 0) {
            r.align();
            r.refill();
            const uint32_t n = r.take(16), nn = r.take(16);
            if (r.cut() || n != (~nn & 0xFFFF)) return std::nullopt;
            uint32_t left = n;
            // Whole bytes still in the buffer first, then straight from the input.
            while (left && r.count >= 8) {
                if (at >= room) return std::nullopt;
                out[at++] = uint8_t(r.take(8));
                --left;
            }
            if (left) {
                r.buf = 0;
                if (r.len - r.pos < left || room - at < left) return std::nullopt;
                std::memcpy(out + at, r.in + r.pos, left);
                at += left;
                r.pos += left;
            }
        } else if (type == 1) {
            const Fixed& f = fixed();
            if (!codes(r, f.lit, f.dist, out, room, at)) return std::nullopt;
        } else if (type == 2) {
            r.refill();
            const int nlen = int(r.take(5)) + 257, ndist = int(r.take(5)) + 1, ncode = int(r.take(4)) + 4;
            if (nlen > 286 || ndist > 30) return std::nullopt;
            static constexpr uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            uint8_t lengths[19] = {};
            for (int k = 0; k < ncode; ++k) {
                if (r.count < 3) r.refill();
                lengths[order[k]] = uint8_t(r.take(3));
            }
            if (!build(lengths, 19, Set::Lengths, dynamic->lengths, kCodeBits, kCodeRoom)) return std::nullopt;
            uint8_t all[286 + 30] = {};
            int k = 0;
            while (k < nlen + ndist) {
                if (r.count < 14) r.refill();
                // (A complete set: every look-up is a symbol's.)
                const uint32_t e = dynamic->lengths[low_bits(r.buf, kCodeBits)];
                if (!(e & kLiteral)) return std::nullopt;
                r.drop(bits_of(e));
                const uint32_t s = value_of(e);
                if (s < 16) {
                    all[k++] = uint8_t(s);
                    continue;
                }
                uint8_t value = 0;
                int repeat;
                if (s == 16) {
                    if (k == 0) return std::nullopt;
                    value = all[k - 1];
                    repeat = 3 + int(r.take(2));
                } else if (s == 17) {
                    repeat = 3 + int(r.take(3));
                } else {
                    repeat = 11 + int(r.take(7));
                }
                if (k + repeat > nlen + ndist) return std::nullopt;
                while (repeat--) all[k++] = value;
            }
            if (r.cut() || all[256] == 0) return std::nullopt;
            if (!build(all, nlen, Set::Literals, dynamic->lit, kLitBits, kLitRoom) ||
                !build(all + nlen, ndist, Set::Distances, dynamic->dist, kDistBits, kDistRoom))
                return std::nullopt;
            if (!codes(r, dynamic->lit, dynamic->dist, out, room, at)) return std::nullopt;
        } else {
            return std::nullopt;
        }
        if (r.cut()) return std::nullopt;
        if (last) break;
    }
    return at;
}

// The CRC register `c` over `len` bytes (64 or more, a multiple of 16), folded
// 64 and then 16 bytes a step by carry-less multiplies, reduced at the end.
uint32_t crc32_folded(uint32_t c, const uint8_t* data, size_t len) {
    const auto load = [](const uint8_t* at) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(at)); };
    const auto fold = [](__m128i x, __m128i by) {
        return _mm_xor_si128(_mm_clmulepi64_si128(x, by, 0x00), _mm_clmulepi64_si128(x, by, 0x11));
    };
    // x^(512+64) and x^512, x^(128+64) and x^128 modulo the polynomial, bits
    // reflected; x^64; the polynomial and its quotient.
    const __m128i by64 = _mm_set_epi64x(0x01c6e41596, 0x0154442bd4);
    const __m128i by16 = _mm_set_epi64x(0x00ccaa009e, 0x01751997d0);
    const __m128i by8 = _mm_set_epi64x(0, 0x0163cd6124);
    const __m128i poly = _mm_set_epi64x(0x01f7011641, 0x01db710641);
    const __m128i low = _mm_setr_epi32(-1, 0, -1, 0);
    __m128i x[4] = {_mm_xor_si128(load(data), _mm_cvtsi32_si128(int(c))), load(data + 16), load(data + 32),
                    load(data + 48)};
    data += 64;
    len -= 64;
    while (len >= 64) {
        for (int i = 0; i < 4; ++i) x[i] = _mm_xor_si128(fold(x[i], by64), load(data + 16 * i));
        data += 64;
        len -= 64;
    }
    __m128i v = x[0];
    for (int i = 1; i < 4; ++i) v = _mm_xor_si128(fold(v, by16), x[i]);
    while (len >= 16) {
        v = _mm_xor_si128(fold(v, by16), load(data));
        data += 16;
        len -= 16;
    }
    v = _mm_xor_si128(_mm_srli_si128(v, 8), _mm_clmulepi64_si128(v, by16, 0x10));
    v = _mm_xor_si128(_mm_srli_si128(v, 4), _mm_clmulepi64_si128(_mm_and_si128(v, low), by8, 0x00));
    __m128i q = _mm_clmulepi64_si128(_mm_and_si128(v, low), poly, 0x10);
    q = _mm_clmulepi64_si128(_mm_and_si128(q, low), poly, 0x00);
    return uint32_t(_mm_extract_epi32(_mm_xor_si128(v, q), 1));
}

bool folds() {
    static const bool has = [] {
        int r[4] = {};
        __cpuid(r, 1);
        // PCLMULQDQ and SSE4.1.
        return (r[2] & (1 << 1)) != 0 && (r[2] & (1 << 19)) != 0;
    }();
    return has;
}

}  // namespace

uint32_t crc32(uint32_t crc, const uint8_t* data, size_t len) {
    const auto& t = crc_tables().t;
    uint32_t c = ~crc;
    if (len >= 64 && folds()) {
        const size_t whole = len & ~size_t(15);
        c = crc32_folded(c, data, whole);
        data += whole;
        len -= whole;
    }
    while (len >= 8) {
        uint32_t a, b;
        std::memcpy(&a, data, 4);
        std::memcpy(&b, data + 4, 4);
        a ^= c;
        c = t[7][a & 0xFF] ^ t[6][(a >> 8) & 0xFF] ^ t[5][(a >> 16) & 0xFF] ^ t[4][a >> 24] ^ t[3][b & 0xFF] ^
            t[2][(b >> 8) & 0xFF] ^ t[1][(b >> 16) & 0xFF] ^ t[0][b >> 24];
        data += 8;
        len -= 8;
    }
    while (len--) c = (c >> 8) ^ t[0][(c ^ *data++) & 0xFF];
    return ~c;
}

uint32_t adler32(uint32_t adler, const uint8_t* data, size_t len) {
    uint32_t a = adler & 0xFFFF, b = adler >> 16;
    // 32 bytes a step: `a` gains the bytes' sum, `b` 32 times `a` before
    // the step and the bytes weighted 32 down to 1. Up to 128 steps between
    // reductions (every sum stays far below 2^32 per lane).
    const __m256i zero = _mm256_setzero_si256();
    const __m256i ones = _mm256_set1_epi16(1);
    const __m256i weights = _mm256_setr_epi8(32, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15,
                                             14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1);
    const auto sum = [](__m256i v) {
        alignas(32) uint32_t l[8];
        _mm256_store_si256(reinterpret_cast<__m256i*>(l), v);
        uint64_t s = 0;
        for (const uint32_t x : l) s += x;
        return s;
    };
    while (len >= 32) {
        const size_t steps = std::min<size_t>(len / 32, 128);
        __m256i bytes = zero, before = zero, weighted = zero;
        for (size_t k = 0; k < steps; ++k) {
            const __m256i d = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data));
            before = _mm256_add_epi32(before, bytes);
            bytes = _mm256_add_epi32(bytes, _mm256_sad_epu8(d, zero));
            weighted = _mm256_add_epi32(weighted, _mm256_madd_epi16(_mm256_maddubs_epi16(d, weights), ones));
            data += 32;
        }
        len -= steps * 32;
        const uint64_t bb = b + 32 * steps * uint64_t(a) + 32 * sum(before) + sum(weighted);
        a = uint32_t((a + sum(bytes)) % 65521);
        b = uint32_t(bb % 65521);
    }
    while (len) {
        // The most bytes before `b` could overflow 32 bits.
        size_t k = len < 5552 ? len : 5552;
        len -= k;
        while (k--) {
            a += *data++;
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return b << 16 | a;
}

std::optional<size_t> inflate(const uint8_t* in, size_t len, uint8_t* out, size_t room) {
    if (len < 2) return std::nullopt;
    const uint32_t cmf = in[0], flg = in[1];
    // Deflate, a window of at most 32 KiB, the header's check, no preset
    // dictionary.
    if ((cmf & 0xF) != 8 || (cmf >> 4) > 7 || (cmf << 8 | flg) % 31 != 0 || (flg & 0x20) != 0) return std::nullopt;
    Reader r{in + 2, len - 2};
    const auto written = blocks(r, out, room);
    if (!written) return std::nullopt;
    const size_t at = *written;
    // The Adler-32 of the output, big-endian, from the next whole byte.
    r.align();
    r.refill();
    uint32_t check = 0;
    for (int i = 0; i < 4; ++i) check = check << 8 | r.take(8);
    if (r.cut() || adler32(1, out, at) != check) return std::nullopt;
    return at;
}

std::optional<size_t> inflate_raw(const uint8_t* in, size_t len, uint8_t* out, size_t room) {
    Reader r{in, len};
    return blocks(r, out, room);
}

}  // namespace vicious::hle::zlib
