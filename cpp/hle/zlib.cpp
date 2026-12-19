// zlib streams and their checksums, our own code (cpp\hle\zlib.h).
//
// The inflate reads a 64-bit bit buffer refilled eight bytes at a time and
// decodes each Huffman code through one table look-up (codes longer than
// the table's first level through a second one). While the input and the
// room both have a margin left, a fast loop runs without checking either per
// code, takes up to three literals between refills and copies matches in
// whole words (never past the match's end). Stored, fixed and dynamic
// blocks; every bad code, bad distance, cut stream or write past the room
// ends it with none, as zlib's own inflate would end with an error. The
// Adler-32 takes 32 bytes a step (AVX2).
#include "hle/zlib.h"

#include <immintrin.h>

#include <algorithm>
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

// An entry: value << 16 | kind << 12 | extra << 8 | bits. `bits` is what
// the code takes from the buffer at this level; `extra` the extra bits
// after it (a second-level table: its bits); `value` the literal, the base
// of a length or distance, the code length symbol, or where the
// second-level table starts.
enum Kind : uint32_t { kLiteral = 0, kBase = 1, kEnd = 2, kNext = 3, kBad = 4 };

constexpr uint32_t entry(uint32_t kind, uint32_t value, uint32_t extra, uint32_t bits) {
    return value << 16 | kind << 12 | extra << 8 | bits;
}
constexpr uint32_t kind_of(uint32_t e) { return (e >> 12) & 0xF; }
constexpr uint32_t value_of(uint32_t e) { return e >> 16; }
constexpr uint32_t extra_of(uint32_t e) { return (e >> 8) & 0xF; }
constexpr uint32_t bits_of(uint32_t e) { return e & 0xFF; }
constexpr uint32_t kBadEntry = entry(kBad, 0, 0, 0);

constexpr uint16_t kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,  25,
                                    33,   49,   65,   97,   129,  193,   257,   385,   513, 769,
                                    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// Which alphabet a table codes; the code-length set must be complete, a
// literal/length or distance set may be incomplete only when its one code
// is one bit long (zlib's rule), and a set of no codes at all is allowed.
enum class Set { Literals, Distances, Lengths };

uint32_t symbol_entry(Set set, int s) {
    switch (set) {
        case Set::Literals:
            if (s < 256) return entry(kLiteral, uint32_t(s), 0, 0);
            if (s == 256) return entry(kEnd, 0, 0, 0);
            if (s < 286) return entry(kBase, kLenBase[s - 257], kLenExtra[s - 257], 0);
            return kBadEntry;
        case Set::Distances:
            if (s < 30) return entry(kBase, kDistBase[s], kDistExtra[s], 0);
            return kBadEntry;
        case Set::Lengths:
            return entry(kLiteral, uint32_t(s), 0, 0);
    }
    return kBadEntry;
}

uint32_t reverse(uint32_t code, int len) {
    uint32_t r = 0;
    for (int i = 0; i < len; ++i) r |= ((code >> i) & 1) << (len - 1 - i);
    return r;
}

// Builds `table` (room for `room` entries, `primary` first-level bits) from
// the code lengths of `n` symbols; false for a set the stream may not hold.
bool build(const uint8_t* lengths, int n, Set set, uint32_t* table, int primary, size_t room) {
    uint16_t count[kMaxBits + 1] = {};
    for (int s = 0; s < n; ++s) count[lengths[s]]++;
    count[0] = 0;
    int left = 1;
    for (int len = 1; len <= kMaxBits; ++len) {
        left <<= 1;
        left -= count[len];
        if (left < 0) return false;
    }
    int longest = 0;
    for (int len = kMaxBits; len > 0; --len)
        if (count[len]) {
            longest = len;
            break;
        }
    if (left > 0 && longest > 0 && (set == Set::Lengths || longest != 1)) return false;
    const uint32_t first = 1u << primary;
    for (uint32_t i = 0; i < first; ++i) table[i] = kBadEntry;
    const int sub = longest > primary ? longest - primary : 0;
    size_t next = first;
    uint32_t next_code[kMaxBits + 1] = {};
    uint32_t code = 0;
    for (int len = 1; len <= kMaxBits; ++len) {
        code = (code + count[len - 1]) << 1;
        next_code[len] = code;
    }
    for (int s = 0; s < n; ++s) {
        const int len = lengths[s];
        if (!len) continue;
        const uint32_t r = reverse(next_code[len]++, len);
        const uint32_t e = symbol_entry(set, s);
        if (len <= primary) {
            for (uint32_t i = r; i < first; i += 1u << len) table[i] = e | uint32_t(len);
            continue;
        }
        const uint32_t prefix = r & (first - 1);
        uint32_t at;
        if (kind_of(table[prefix]) != kNext) {
            if (next + (size_t(1) << sub) > room) return false;
            at = uint32_t(next);
            next += size_t(1) << sub;
            for (uint32_t j = 0; j < (1u << sub); ++j) table[at + j] = kBadEntry;
            table[prefix] = entry(kNext, at, uint32_t(sub), uint32_t(primary));
        } else {
            at = value_of(table[prefix]);
        }
        const int rest = len - primary;
        for (uint32_t j = r >> primary; j < (1u << sub); j += 1u << rest) table[at + j] = e | uint32_t(rest);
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

    // At least 56 bits in the buffer, with eight bytes of input left.
    void refill_fast() {
        uint64_t v;
        std::memcpy(&v, in + pos, 8);
        buf |= v << count;
        pos += size_t(63 - count) >> 3;
        count |= 56;
    }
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
    uint32_t e = table[r.buf & ((uint64_t(1) << primary) - 1)];
    if (kind_of(e) == kNext) {
        r.drop(uint32_t(primary));
        e = table[value_of(e) + (r.buf & ((uint64_t(1) << extra_of(e)) - 1))];
    }
    r.drop(bits_of(e));
    return e;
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

// The most one turn of the fast loop writes: three literals, or two and a
// match.
constexpr size_t kFastRoom = 2 + 258 + 1;

// A block's codes while at least 16 bytes of input and kFastRoom bytes of
// room are left: neither checked per code, up to three literals between
// refills (a first-level code is at most 11 bits). True at the block's end,
// false for a bad code or distance, none once a margin runs out (the
// careful loop carries on).
std::optional<bool> codes_fast(Reader& r, const uint32_t* lit, const uint32_t* dist, uint8_t* out, size_t room,
                               size_t& at) {
    constexpr uint64_t kLitMask = (uint64_t(1) << kLitBits) - 1;
    while (r.len - r.pos >= 16 && room - at >= kFastRoom) {
        r.refill_fast();
        uint32_t e = lit[r.buf & kLitMask];
        if (kind_of(e) == kLiteral) {
            r.drop(bits_of(e));
            out[at++] = uint8_t(value_of(e));
            e = lit[r.buf & kLitMask];
            if (kind_of(e) == kLiteral) {
                r.drop(bits_of(e));
                out[at++] = uint8_t(value_of(e));
                e = lit[r.buf & kLitMask];
                if (kind_of(e) == kLiteral) {
                    r.drop(bits_of(e));
                    out[at++] = uint8_t(value_of(e));
                    continue;
                }
            }
            // A length and distance take up to 48 bits.
            r.refill_fast();
        }
        if (kind_of(e) == kNext) {
            r.drop(uint32_t(kLitBits));
            e = lit[value_of(e) + (r.buf & ((uint64_t(1) << extra_of(e)) - 1))];
            if (kind_of(e) == kLiteral) {
                r.drop(bits_of(e));
                out[at++] = uint8_t(value_of(e));
                continue;
            }
        }
        r.drop(bits_of(e));
        const uint32_t kind = kind_of(e);
        if (kind == kEnd) return true;
        if (kind != kBase) return false;
        const size_t length = value_of(e) + r.take(extra_of(e));
        e = decode(r, dist, kDistBits);
        if (kind_of(e) != kBase) return false;
        const size_t back = value_of(e) + r.take(extra_of(e));
        if (back > at) return false;
        copy_match(out + at, back, length);
        at += length;
    }
    return std::nullopt;
}

// One block's codes into `out`; false for a bad code or distance, or a
// write past the room.
bool codes(Reader& r, const uint32_t* lit, const uint32_t* dist, uint8_t* out, size_t room, size_t& at) {
    if (const std::optional<bool> done = codes_fast(r, lit, dist, out, room, at)) return *done;
    for (;;) {
        // One length and distance take at most 48 bits.
        if (r.count < 48) r.refill();
        uint32_t e = decode(r, lit, kLitBits);
        const uint32_t kind = kind_of(e);
        if (kind == kLiteral) {
            if (at >= room) return false;
            out[at++] = uint8_t(value_of(e));
            continue;
        }
        if (kind == kEnd) return true;
        if (kind != kBase) return false;
        const size_t length = value_of(e) + r.take(extra_of(e));
        e = decode(r, dist, kDistBits);
        if (kind_of(e) != kBase) return false;
        const size_t back = value_of(e) + r.take(extra_of(e));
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
                const uint32_t e = decode(r, dynamic->lengths, kCodeBits);
                if (kind_of(e) != kLiteral) return std::nullopt;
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

}  // namespace

uint32_t crc32(uint32_t crc, const uint8_t* data, size_t len) {
    const auto& t = crc_tables().t;
    uint32_t c = ~crc;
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
