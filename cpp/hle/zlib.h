// zlib streams (RFC 1950 over RFC 1951) and their checksums, our own code:
// the storage queue's inflate and its decoded-result store's checks
// (dstorage.cpp, dstore.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace vicious::hle::zlib {

// CRC-32 (the zlib and PNG one) of `len` bytes, continued from `crc` (0 to
// start).
uint32_t crc32(uint32_t crc, const uint8_t* data, size_t len);
// Adler-32 of `len` bytes, continued from `adler` (1 to start).
uint32_t adler32(uint32_t adler, const uint8_t* data, size_t len);

// Inflates the zlib stream in `in` into `out` (room for `room` bytes): the
// bytes written once the stream has ended with its checksum right. None for
// a bad header (another method, a window over 32 KiB, a preset
// dictionary), a corrupt or cut stream, a wrong checksum, or one that does
// not fit in `room`. A stream that ends short of `room` passes; bytes after
// the stream's end are not read.
std::optional<size_t> inflate(const uint8_t* in, size_t len, uint8_t* out, size_t room);
// Inflates the raw deflate stream (RFC 1951: no header, no checksum) in
// `in` into `out` (room for `room` bytes): the bytes written once its last
// block has ended. None for a corrupt or cut stream or one that does not
// fit in `room`; bytes after the stream's end are not read.
std::optional<size_t> inflate_raw(const uint8_t* in, size_t len, uint8_t* out, size_t room);

}  // namespace vicious::hle::zlib
