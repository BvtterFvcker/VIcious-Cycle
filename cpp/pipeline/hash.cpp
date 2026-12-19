#include "pipeline/hash.h"

#include <intrin.h>
#include <immintrin.h>

#include <algorithm>
#include <atomic>
#include <cstring>

namespace vicious::pipeline {
namespace {

constexpr std::array<uint32_t, 8> kIv = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                         0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
constexpr uint8_t kOrder[16] = {2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8};

enum : uint32_t { kChunkStart = 1, kChunkEnd = 2, kParent = 4, kRoot = 8 };

inline uint32_t rotr(uint32_t v, int n) { return (v >> n) | (v << (32 - n)); }

inline void mix(uint32_t* s, int a, int b, int c, int d, uint32_t x, uint32_t y) {
    s[a] = s[a] + s[b] + x;
    s[d] = rotr(s[d] ^ s[a], 16);
    s[c] = s[c] + s[d];
    s[b] = rotr(s[b] ^ s[c], 12);
    s[a] = s[a] + s[b] + y;
    s[d] = rotr(s[d] ^ s[a], 8);
    s[c] = s[c] + s[d];
    s[b] = rotr(s[b] ^ s[c], 7);
}

// The 16-word state after seven rounds, the second half folded in.
std::array<uint32_t, 16> compress(const std::array<uint32_t, 8>& cv, const std::array<uint32_t, 16>& block,
                                  uint64_t counter, uint32_t block_len, uint32_t flags) {
    uint32_t s[16] = {cv[0], cv[1], cv[2], cv[3], cv[4], cv[5], cv[6], cv[7],
                      kIv[0], kIv[1], kIv[2], kIv[3],
                      uint32_t(counter), uint32_t(counter >> 32), block_len, flags};
    std::array<uint32_t, 16> m = block;
    for (int round = 0; round < 7; ++round) {
        mix(s, 0, 4, 8, 12, m[0], m[1]);
        mix(s, 1, 5, 9, 13, m[2], m[3]);
        mix(s, 2, 6, 10, 14, m[4], m[5]);
        mix(s, 3, 7, 11, 15, m[6], m[7]);
        mix(s, 0, 5, 10, 15, m[8], m[9]);
        mix(s, 1, 6, 11, 12, m[10], m[11]);
        mix(s, 2, 7, 8, 13, m[12], m[13]);
        mix(s, 3, 4, 9, 14, m[14], m[15]);
        if (round < 6) {
            std::array<uint32_t, 16> next;
            for (int i = 0; i < 16; ++i) next[i] = m[kOrder[i]];
            m = next;
        }
    }
    std::array<uint32_t, 16> out;
    for (int i = 0; i < 8; ++i) {
        out[i] = s[i] ^ s[i + 8];
        out[i + 8] = s[i + 8] ^ cv[i];
    }
    return out;
}

std::array<uint32_t, 16> words_of(const uint8_t* bytes) {
    std::array<uint32_t, 16> w;
    for (int i = 0; i < 16; ++i) {
        w[i] = uint32_t(bytes[4 * i]) | uint32_t(bytes[4 * i + 1]) << 8 | uint32_t(bytes[4 * i + 2]) << 16 |
               uint32_t(bytes[4 * i + 3]) << 24;
    }
    return w;
}

// --- eight chunks at once (AVX2): lane l holds chunk l's state.

// AVX2 present and its registers saved by the OS.
bool has_avx2() {
    int r[4];
    __cpuid(r, 0);
    if (r[0] < 7) return false;
    __cpuid(r, 1);
    const bool osxsave = ((r[2] >> 27) & 1) != 0, avx = ((r[2] >> 28) & 1) != 0;
    if (!osxsave || !avx || (_xgetbv(0) & 6) != 6) return false;
    __cpuidex(r, 7, 0);
    return ((r[1] >> 5) & 1) != 0;
}

const bool kAvx2 = has_avx2();
std::atomic<bool> g_wide{true};

bool wide() { return kAvx2 && g_wide.load(std::memory_order_relaxed); }

template <int N>
inline __m256i rotr8(__m256i x) {
    return _mm256_or_si256(_mm256_srli_epi32(x, N), _mm256_slli_epi32(x, 32 - N));
}

// mix() on eight states.
inline void mix8(__m256i* s, int a, int b, int c, int d, __m256i x, __m256i y) {
    s[a] = _mm256_add_epi32(_mm256_add_epi32(s[a], s[b]), x);
    s[d] = rotr8<16>(_mm256_xor_si256(s[d], s[a]));
    s[c] = _mm256_add_epi32(s[c], s[d]);
    s[b] = rotr8<12>(_mm256_xor_si256(s[b], s[c]));
    s[a] = _mm256_add_epi32(_mm256_add_epi32(s[a], s[b]), y);
    s[d] = rotr8<8>(_mm256_xor_si256(s[d], s[a]));
    s[c] = _mm256_add_epi32(s[c], s[d]);
    s[b] = rotr8<7>(_mm256_xor_si256(s[b], s[c]));
}

// The chaining values of the eight whole chunks at `data` (8 KiB), whose
// chunk counters are `first` to `first + 7`: for each, what a chunk's
// sixteen compressions give one block at a time (chunk_node(..).chain()).
void chunks8(const uint8_t* data, uint64_t first, std::array<uint32_t, 8> out[8]) {
    __m256i cv[8];
    for (int i = 0; i < 8; ++i) cv[i] = _mm256_set1_epi32(int(kIv[i]));
    alignas(32) uint32_t lo[8], hi[8];
    for (int l = 0; l < 8; ++l) {
        lo[l] = uint32_t(first + uint64_t(l));
        hi[l] = uint32_t((first + uint64_t(l)) >> 32);
    }
    const __m256i counter_lo = _mm256_load_si256(reinterpret_cast<const __m256i*>(lo));
    const __m256i counter_hi = _mm256_load_si256(reinterpret_cast<const __m256i*>(hi));
    // Lane l reads chunk l: 1024 bytes apart.
    const __m256i lanes = _mm256_setr_epi32(0, 1024, 2048, 3072, 4096, 5120, 6144, 7168);
    for (int block = 0; block < 16; ++block) {
        __m256i m[16];
        for (int w = 0; w < 16; ++w)
            m[w] = _mm256_i32gather_epi32(reinterpret_cast<const int*>(data + block * 64 + w * 4), lanes, 1);
        const uint32_t flags = (block == 0 ? kChunkStart : 0u) | (block == 15 ? kChunkEnd : 0u);
        __m256i s[16] = {cv[0], cv[1], cv[2], cv[3], cv[4], cv[5], cv[6], cv[7],
                         _mm256_set1_epi32(int(kIv[0])), _mm256_set1_epi32(int(kIv[1])),
                         _mm256_set1_epi32(int(kIv[2])), _mm256_set1_epi32(int(kIv[3])),
                         counter_lo, counter_hi, _mm256_set1_epi32(64), _mm256_set1_epi32(int(flags))};
        for (int round = 0; round < 7; ++round) {
            mix8(s, 0, 4, 8, 12, m[0], m[1]);
            mix8(s, 1, 5, 9, 13, m[2], m[3]);
            mix8(s, 2, 6, 10, 14, m[4], m[5]);
            mix8(s, 3, 7, 11, 15, m[6], m[7]);
            mix8(s, 0, 5, 10, 15, m[8], m[9]);
            mix8(s, 1, 6, 11, 12, m[10], m[11]);
            mix8(s, 2, 7, 8, 13, m[12], m[13]);
            mix8(s, 3, 4, 9, 14, m[14], m[15]);
            if (round < 6) {
                __m256i next[16];
                for (int i = 0; i < 16; ++i) next[i] = m[kOrder[i]];
                std::copy_n(next, 16, m);
            }
        }
        for (int i = 0; i < 8; ++i) cv[i] = _mm256_xor_si256(s[i], s[i + 8]);
    }
    alignas(32) uint32_t words[8][8];
    for (int i = 0; i < 8; ++i) _mm256_store_si256(reinterpret_cast<__m256i*>(words[i]), cv[i]);
    for (int l = 0; l < 8; ++l)
        for (int i = 0; i < 8; ++i) out[l][i] = words[i][l];
}

}  // namespace

bool hash_wide(bool on) {
    g_wide.store(on, std::memory_order_relaxed);
    return wide();
}

Hasher::Hasher() { chunk_.cv = kIv; }

Hasher::Words Hasher::Node::chain() const {
    auto s = compress(cv, block, counter, block_len, flags);
    Words w;
    std::copy_n(s.begin(), 8, w.begin());
    return w;
}

std::array<uint8_t, 32> Hasher::Node::root() const {
    auto s = compress(cv, block, 0, block_len, flags | kRoot);
    std::array<uint8_t, 32> out;
    for (int i = 0; i < 8; ++i) {
        for (int b = 0; b < 4; ++b) out[4 * i + b] = uint8_t(s[i] >> (8 * b));
    }
    return out;
}

Hasher::Node Hasher::chunk_node(const Chunk& c) {
    return Node{c.cv, words_of(c.block.data()), c.index, c.block_len,
                (c.blocks_done == 0 ? kChunkStart : 0u) | kChunkEnd};
}

Hasher::Node Hasher::parent_node(const Words& left, const Words& right) {
    std::array<uint32_t, 16> block;
    std::copy(left.begin(), left.end(), block.begin());
    std::copy(right.begin(), right.end(), block.begin() + 8);
    return Node{kIv, block, 0, 64, kParent};
}

// A finished chunk joins the tree: each trailing zero bit of the chunk
// count closes one complete subtree.
void Hasher::push_chunk(Words cv, uint64_t chunks) {
    while ((chunks & 1) == 0) {
        cv = parent_node(stack_[--depth_], cv).chain();
        chunks >>= 1;
    }
    stack_[depth_++] = cv;
}

void Hasher::update(const uint8_t* data, size_t len) {
    while (len > 0) {
        if (chunk_.len() == 1024) {
            Words cv = chunk_node(chunk_).chain();
            uint64_t chunks = chunk_.index + 1;
            push_chunk(cv, chunks);
            chunk_ = Chunk{};
            chunk_.cv = kIv;
            chunk_.index = chunks;
        }
        // Eight whole chunks at a time, from a chunk's start, when more
        // input follows them (the last chunk waits: it may be the root's).
        if (chunk_.len() == 0 && len > 8 * 1024 && wide()) {
            std::array<uint32_t, 8> cvs[8];
            chunks8(data, chunk_.index, cvs);
            for (int l = 0; l < 8; ++l) push_chunk(cvs[l], chunk_.index + uint64_t(l) + 1);
            chunk_.index += 8;
            data += 8 * 1024;
            len -= 8 * 1024;
            continue;
        }
        // The last block of a chunk waits: it may be the root's.
        if (chunk_.block_len == 64) {
            auto s = compress(chunk_.cv, words_of(chunk_.block.data()), chunk_.index, 64,
                              chunk_.blocks_done == 0 ? kChunkStart : 0u);
            std::copy_n(s.begin(), 8, chunk_.cv.begin());
            ++chunk_.blocks_done;
            chunk_.block.fill(0);
            chunk_.block_len = 0;
        }
        size_t room = std::min<size_t>(64 - chunk_.block_len, 1024 - chunk_.len());
        size_t take = std::min(room, len);
        std::memcpy(chunk_.block.data() + chunk_.block_len, data, take);
        chunk_.block_len += uint32_t(take);
        data += take;
        len -= take;
    }
}

std::array<uint8_t, 32> Hasher::finish() const {
    Node node = chunk_node(chunk_);
    for (size_t i = depth_; i > 0; --i) node = parent_node(stack_[i - 1], node.chain());
    return node.root();
}

}  // namespace vicious::pipeline
