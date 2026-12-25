// Which pages of a buffer's upload differ from its upload before.
//
// The title locks buffers of a megabyte or two every frame and writes little
// of them; the graphics queue waits for the copies of all of it. LastUpload
// keeps a sum of every page the card has of one buffer. The next upload is
// read in steps that stay in the near caches, and a page whose sum is the same
// is left out: the card has those bytes. That holds only where nothing but
// these uploads writes the buffer on the card, for which the caller answers
// (others_write).
//
// The sum is 128 bits: four lanes of two AES rounds a 16-byte block, then the
// lanes folded the same way. Each step is a one-to-one map of the lane for a
// fixed block and of the block for a fixed lane, so a change within one block
// always shows.
#pragma once

#include <intrin.h>
#include <wmmintrin.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace vicious::gpu::mirror {

// Parts of an upload, each its offset and length, ascending and apart.
using UploadParts = std::vector<std::pair<uint64_t, uint64_t>>;

class LastUpload {
public:
    static constexpr size_t PAGE_BYTES = 4096;
    // Title memory is read this much at a time.
    static constexpr size_t STEP = 4 * PAGE_BYTES;

    // Whether this processor can take the sums (AES-NI).
    static bool supported() {
        static const bool has = [] {
            int r[4] = {};
            __cpuid(r, 1);
            return (r[2] >> 25 & 1) != 0;
        }();
        return has;
    }

    // Something else may write the buffer on the card from now on: what the
    // sums say no longer holds, now or later, and every upload is whole.
    void others_write() {
        whole_ = true;
        sums_.clear();
        sums_.shrink_to_fit();
    }

    // Puts what read(at, to, n) gives for the buffer's `len` bytes into `into`,
    // its upload memory (written only, in order), and answers which parts of it
    // are filled and go to the card: all of it, or the pages that changed
    // (none: the card has the bytes). Sums are kept from the second upload on:
    // most buffers are written once.
    template <typename Read>
    UploadParts take(uint8_t* into, size_t len, Read&& read) {
        if (whole_ || !supported() || !std::exchange(written_, true)) {
            read(size_t(0), into, len);
            return {{0, len}};
        }
        alignas(64) static thread_local uint8_t now[STEP];
        const size_t pages = (len + PAGE_BYTES - 1) / PAGE_BYTES;
        const bool known = sums_.size() == pages;
        if (!known) sums_.assign(pages, Sum{});
        UploadParts parts;
        for (size_t at = 0; at < len; at += STEP) {
            const size_t step = std::min(STEP, len - at);
            read(at, now, step);
            for (size_t p = 0; p < step; p += PAGE_BYTES) {
                const size_t n = std::min(PAGE_BYTES, step - p), place = at + p;
                const Sum sum = sum_of(now + p, n);
                Sum& kept = sums_[place / PAGE_BYTES];
                if (known && sum == kept) continue;
                kept = sum;
                std::memcpy(into + place, now + p, n);
                if (!parts.empty() && parts.back().first + parts.back().second == place) parts.back().second += n;
                else parts.emplace_back(place, n);
            }
        }
        return parts;
    }

private:
    using Sum = std::array<uint64_t, 2>;

    static __m128i step(__m128i lane, __m128i block) {
        const __m128i k = _mm_set_epi64x(0x243F6A8885A308D3, 0x13198A2E03707344);
        return _mm_aesenc_si128(_mm_aesenc_si128(_mm_xor_si128(lane, block), k), k);
    }

    // A rest that fills no 64 bytes has zeros behind it: a page's length is the
    // same from one upload to the next.
    static Sum sum_of(const uint8_t* bytes, size_t n) {
        __m128i lane[4] = {_mm_set_epi64x(1, 2), _mm_set_epi64x(3, 4), _mm_set_epi64x(5, 6), _mm_set_epi64x(7, 8)};
        auto round = [&](const uint8_t* at) {
            for (int i = 0; i < 4; ++i)
                lane[i] = step(lane[i], _mm_loadu_si128(reinterpret_cast<const __m128i*>(at + 16 * i)));
        };
        size_t at = 0;
        for (; at + 64 <= n; at += 64) round(bytes + at);
        if (at < n) {
            alignas(16) uint8_t rest[64] = {};
            std::memcpy(rest, bytes + at, n - at);
            round(rest);
        }
        __m128i all = lane[0];
        for (int i = 1; i < 4; ++i) all = step(all, lane[i]);
        Sum out;
        _mm_storeu_si128(reinterpret_cast<__m128i*>(out.data()), all);
        return out;
    }

    bool written_ = false;
    bool whole_ = false;
    std::vector<Sum> sums_;
};

}  // namespace vicious::gpu::mirror
