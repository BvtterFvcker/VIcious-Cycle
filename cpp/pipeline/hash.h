// BLAKE3 with a 32-byte result: the name of every converted result in the
// cache is this hash of the converter and its input.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vicious::pipeline {

// Whole chunks are hashed eight at a time with AVX2 where the CPU has it
// (on unless turned off here); the hash is the same either way. Returns
// whether that is in use after the call. Off only for the tests, which
// compare the two.
bool hash_wide(bool on);

class Hasher {
public:
    Hasher();
    void update(const uint8_t* data, size_t len);
    std::array<uint8_t, 32> finish() const;

private:
    using Words = std::array<uint32_t, 8>;

    // The chunk being read: up to 1024 bytes, 16 blocks of 64.
    struct Chunk {
        Words cv;
        uint64_t index = 0;
        std::array<uint8_t, 64> block{};
        uint32_t block_len = 0;
        uint32_t blocks_done = 0;
        size_t len() const { return size_t(blocks_done) * 64 + block_len; }
    };

    // A compression not run yet: the root one is run with the root flag.
    struct Node {
        Words cv;
        std::array<uint32_t, 16> block;
        uint64_t counter;
        uint32_t block_len;
        uint32_t flags;
        Words chain() const;
        std::array<uint8_t, 32> root() const;
    };

    static Node chunk_node(const Chunk& c);
    static Node parent_node(const Words& left, const Words& right);
    void push_chunk(Words cv, uint64_t chunks);

    Chunk chunk_;
    // Subtree values waiting for their right sibling; 54 levels cover 2^64 bytes.
    std::array<Words, 54> stack_{};
    size_t depth_ = 0;
};

}  // namespace vicious::pipeline
