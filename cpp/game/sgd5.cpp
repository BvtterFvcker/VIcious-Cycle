// SGD5: the engine's shader file (cpp\bridge\game.h). Each record holds one
// shader container, deflate-packed. The header tables are not decoded yet,
// so records are found by their marker and cross-checked by their sizes:
//
//   u8 name length (with NUL), name, NUL, u8 kind,
//   u32 n, u32 0x000DDCE7, u32 n, u32 unpacked size, raw deflate (n - 12 bytes)
#include <algorithm>
#include <cstring>
#include <vector>

#include "bridge/game.h"
#include "hle/zlib.h"

namespace {

constexpr uint8_t kMagic[4] = {'S', 'G', 'D', '5'};
constexpr uint8_t kMarker[4] = {0xE7, 0xDC, 0x0D, 0x00};
// Containers are at most a few MiB; refuse to allocate for absurd sizes.
constexpr size_t kMaxUnpacked = 64u << 20;

bool printable(uint8_t b) { return b >= 0x21 && b <= 0x7E; }

// The printable name that ends at `nul` and follows its length byte: its
// start, or false.
bool name_before(const uint8_t* file, size_t nul, size_t& start, size_t& len) {
    size_t run = nul;
    while (run > 0 && printable(file[run - 1])) --run;
    // From 32 characters on, the length byte is printable too.
    for (size_t l = run > 0 ? run - 1 : 0; l < nul; ++l)
        if (size_t(file[l]) == nul - l) {
            start = l + 1;
            len = nul - l - 1;
            return true;  // the bytes are printable ASCII, so valid UTF-8
        }
    return false;
}

uint32_t u32_at(const uint8_t* f, size_t at) {
    uint32_t v;
    std::memcpy(&v, f + at, 4);
    return v;
}

}  // namespace

extern "C" int32_t vicious_game_is_sgd5(const uint8_t* file, size_t len) {
    return std::search(file, file + len, kMagic, kMagic + 4) != file + len;
}

// Every record, in file order: calls `each(context, record)`.
extern "C" void vicious_game_sgd5_records(const uint8_t* file, size_t len,
                                          void (*each)(void* context, const vicious_game_sgd5_record* record),
                                          void* context) {
    const uint8_t* end = file + len;
    for (const uint8_t* p = std::search(file, end, kMarker, kMarker + 4); p != end;
         p = std::search(p + 1, end, kMarker, kMarker + 4)) {
        const size_t at = size_t(p - file);
        if (at < 6 || at + 12 > len) continue;
        const size_t n = u32_at(file, at - 4);
        const size_t unpacked = u32_at(file, at + 8);
        if (u32_at(file, at + 4) != n || n < 12 || unpacked > kMaxUnpacked) continue;
        if (at + n > len) continue;
        vicious_game_sgd5_record r{};
        r.offset = at;
        const size_t nul = at - 6;
        r.has_name = file[nul] == 0 && name_before(file, nul, r.name_at, r.name_len);
        r.kind = file[at - 5];
        r.packed_at = at + 12;
        r.packed_len = n - 12;
        r.unpacked_size = unpacked;
        each(context, &r);
    }
}

// The container of a record (packed bytes `packed`), into a buffer from
// `grow(context, size)`; 0 if the stream is corrupt.
extern "C" int32_t vicious_game_sgd5_unpack(const uint8_t* packed, size_t len, size_t unpacked_size,
                                            uint8_t* (*grow)(void* context, size_t size), void* context) {
    std::vector<uint8_t> out(unpacked_size);
    const auto written = vicious::hle::zlib::inflate_raw(packed, len, out.data(), out.size());
    if (!written || *written != unpacked_size) return 0;
    uint8_t* to = grow(context, out.size());
    if (!out.empty()) std::memcpy(to, out.data(), out.size());
    return 1;
}
