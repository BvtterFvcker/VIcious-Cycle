// BLAKE3 with a 32-byte result: the name of every converted result in the
// cache is this hash of the converter and its input.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::pipeline {

class Hasher {
public:
    Hasher() { blake3_hasher_init(&state_); }
    void update(const uint8_t* data, size_t len) { blake3_hasher_update(&state_, data, len); }
    std::array<uint8_t, 32> finish() const {
        std::array<uint8_t, 32> out;
        blake3_hasher_finalize(&state_, out.data(), out.size());
        return out;
    }

private:
    blake3_hasher state_;
};

}  // namespace vicious::pipeline
