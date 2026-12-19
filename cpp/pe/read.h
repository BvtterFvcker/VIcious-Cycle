// What the image and library readers share: a bounded byte cursor, the
// failure they unwind with, text decoding, and the result blob writer.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vicious::pe {

// Thrown inside the readers only; the bridge turns it into the blob's status.
struct Failure {
    uint8_t status;  // VICIOUS_PE_UNSUPPORTED or VICIOUS_PE_MALFORMED
    std::string message;
};

[[noreturn]] inline void malformed(std::string message) { throw Failure{2, std::move(message)}; }
[[noreturn]] inline void unsupported(std::string message) { throw Failure{1, std::move(message)}; }

inline uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
inline uint32_t le32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
inline uint64_t le64(const uint8_t* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

// A window on bytes that only shrinks from the front. A step that does not
// fit empties it and reports false.
struct Bytes {
    const uint8_t* p = nullptr;
    size_t n = 0;

    bool skip(size_t count) {
        if (count > n) {
            p += n;
            n = 0;
            return false;
        }
        p += count;
        n -= count;
        return true;
    }
    // `count` bytes off the front into `out`.
    bool take(size_t count, Bytes& out) {
        if (count > n) {
            p += n;
            n = 0;
            return false;
        }
        out = {p, count};
        p += count;
        n -= count;
        return true;
    }
    // A string up to (not counting) the next NUL; the NUL is consumed.
    bool string(Bytes& out) {
        const void* nul = n ? std::memchr(p, 0, n) : nullptr;
        if (!nul) {
            p += n;
            n = 0;
            return false;
        }
        const size_t len = size_t(static_cast<const uint8_t*>(nul) - p);
        out = {p, len};
        p += len + 1;
        n -= len + 1;
        return true;
    }
    bool string_at(size_t offset, Bytes& out) const {
        Bytes b = *this;
        return b.skip(offset) && b.string(out);
    }
    std::string_view view() const { return {reinterpret_cast<const char*>(p), n}; }
};

// The file's `size` bytes at `offset`; nothing to read always succeeds.
inline std::optional<Bytes> range(const uint8_t* data, size_t len, uint64_t offset, uint64_t size) {
    if (size == 0) return Bytes{data, 0};
    if (offset > len || size > len - offset) return std::nullopt;
    return Bytes{data + offset, size_t(size)};
}

// Text as UTF-8, each ill-formed stretch (the longest start of a valid
// sequence, or one byte) becoming U+FFFD.
std::string lossy(const uint8_t* p, size_t n);
inline std::string lossy(Bytes b) { return lossy(b.p, b.n); }

// Lower-case hex of `v`, no prefix.
std::string hex(uint64_t v);

// The result blob, little-endian: u8 status, then on failure the message
// (str), on success the image or library record (see the decoder in
// cpp\app\image.cpp). str = u32 length + bytes.
struct Blob {
    std::vector<uint8_t> bytes;
    void u8(uint8_t v) { bytes.push_back(v); }
    void u16(uint16_t v) { put(&v, 2); }
    void u32(uint32_t v) { put(&v, 4); }
    void u64(uint64_t v) { put(&v, 8); }
    void str(std::string_view s) {
        u32(uint32_t(s.size()));
        put(s.data(), s.size());
    }
    void put(const void* v, size_t n) {
        const auto* b = static_cast<const uint8_t*>(v);
        bytes.insert(bytes.end(), b, b + n);
    }
};

}  // namespace vicious::pe
