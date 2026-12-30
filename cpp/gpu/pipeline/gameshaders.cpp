// The title's shader containers read out of the game's own files,
// for a Prepare on a PC where the game has never run (created_fill).
//
// The archive keeps each container as one raw deflate stream (RFC 1951),
// at any byte and with nothing before it that says where. So every byte is
// tried as the start of one: a stream of a container decodes to "DXBC" in
// its first four symbols, and the codes a block describes must be complete,
// which leaves next to nothing but the containers themselves. Each one that
// passes is inflated whole, its own length checked, and named by the hash of
// its bytes as the list names it. Nothing of the archive's index is read.
// The title's program holds a few more as they are (the clears): a plain
// container is taken where its own length fits.
//
// About 28,000 streams in 400 MB; a few seconds on all threads.
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>

#include "hle/zlib.h"
#include "core/pc.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::blobs";
constexpr size_t PART = size_t(1) << 20;
// The longest container taken, and the most packed bytes one can have.
constexpr size_t LONGEST = size_t(16) << 20;
// What the start of a stream is judged by: a block's code descriptions
// (at most 320 lengths of up to 14 bits) and four symbols.
constexpr size_t START = 640;

// `n` bits (at most 32) at bit `at` of `p`, which has START bytes to read.
uint32_t bits(const uint8_t* p, size_t at, unsigned n) {
    uint64_t v;
    std::memcpy(&v, p + at / 8, sizeof v);
    return uint32_t((v >> (at % 8)) & ((uint64_t(1) << n) - 1));
}

uint32_t reversed(uint32_t code, unsigned n) {
    uint32_t out = 0;
    for (unsigned i = 0; i < n; i++) out |= ((code >> i) & 1) << (n - 1 - i);
    return out;
}

// Whether the bytes at `p` start a deflate stream that opens with "DXBC".
bool opens(const uint8_t* p) {
    constexpr std::array<uint8_t, 4> OPENING = {'D', 'X', 'B', 'C'};
    const uint32_t type = (p[0] >> 1) & 3;
    if (type == 1) {
        // The fixed codes: a literal under 144 is 0x30 and the literal, eight bits.
        size_t at = 3;
        for (const uint8_t c : OPENING) {
            if (bits(p, at, 8) != reversed(0x30u + c, 8)) return false;
            at += 8;
        }
        return true;
    }
    if (type != 2) return false;
    const uint32_t literals = bits(p, 3, 5) + 257, distances = bits(p, 8, 5) + 1, described = bits(p, 13, 4) + 4;
    if (literals > 286 || distances > 30) return false;
    // The code of the code lengths: complete, or no stream.
    constexpr std::array<uint8_t, 19> ORDER = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint8_t first[19] = {};
    uint32_t filled = 0;
    for (uint32_t i = 0; i < described; i++) {
        const uint32_t n = bits(p, 17 + 3 * size_t(i), 3);
        first[ORDER[i]] = uint8_t(n);
        if (n != 0) filled += 128u >> n;
    }
    if (filled != 128) return false;
    uint8_t symbol[128], length[128];
    uint32_t code = 0;
    for (unsigned n = 1; n <= 7; n++) {
        for (uint32_t s = 0; s < 19; s++) {
            if (first[s] != n) continue;
            for (uint32_t at = reversed(code, n); at < 128; at += 1u << n) {
                symbol[at] = uint8_t(s);
                length[at] = uint8_t(n);
            }
            code++;
        }
        code <<= 1;
    }
    // The lengths of the literals' and the distances' codes.
    uint8_t lengths[320];
    size_t at = 17 + 3 * size_t(described);
    uint32_t have = 0;
    const uint32_t all = literals + distances;
    while (have < all) {
        const uint32_t v = bits(p, at, 7);
        const uint32_t s = symbol[v];
        at += length[v];
        if (s < 16) {
            lengths[have++] = uint8_t(s);
            continue;
        }
        uint8_t with = 0;
        uint32_t times;
        if (s == 16) {
            if (have == 0) return false;
            with = lengths[have - 1];
            times = 3 + bits(p, at, 2);
            at += 2;
        } else if (s == 17) {
            times = 3 + bits(p, at, 3);
            at += 3;
        } else {
            times = 11 + bits(p, at, 7);
            at += 7;
        }
        if (have + times > all) return false;
        std::memset(lengths + have, with, times);
        have += times;
    }
    if (lengths[256] == 0) return false;
    uint32_t count[16] = {};
    for (uint32_t i = 0; i < literals; i++) count[lengths[i]]++;
    count[0] = 0;
    uint32_t next[16] = {}, sum = 0;
    code = 0;
    for (unsigned n = 1; n <= 15; n++) {
        code = (code + count[n - 1]) << 1;
        next[n] = code;
        sum += count[n] << (15 - n);
    }
    if (sum != 32768) return false;
    for (const uint8_t c : OPENING) {
        const uint8_t n = lengths[c];
        if (n == 0) return false;
        uint32_t mine = next[n];
        for (uint32_t i = 0; i < c; i++) mine += lengths[i] == n ? 1 : 0;
        if (bits(p, at, n) != reversed(mine, n)) return false;
        at += n;
    }
    return true;
}

}  // namespace

std::optional<std::unordered_map<std::string, std::vector<uint8_t>>> game_shaders(
    const std::filesystem::path& archive, const std::unordered_set<std::string>& wanted, std::string& error) {
    const HANDLE file = CreateFileW(archive.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = os_error_text(GetLastError());
        return std::nullopt;
    }
    LARGE_INTEGER length{};
    const HANDLE mapping =
        GetFileSizeEx(file, &length) ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
    const uint8_t* data =
        mapping ? static_cast<const uint8_t*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    if (data == nullptr) error = os_error_text(GetLastError());
    std::optional<std::unordered_map<std::string, std::vector<uint8_t>>> out;
    if (data != nullptr) {
        const size_t size = size_t(length.QuadPart);
        out.emplace();
        std::mutex lock;
        std::atomic<size_t> part{0};
        std::atomic<uint64_t> streams{0};
        const auto work = [&] {
            std::vector<uint8_t> room(LONGEST);
            for (;;) {
                const size_t from = part.fetch_add(1) * PART;
                if (from + START >= size) return;
                const size_t to = std::min(from + PART, size - START);
                for (size_t i = from; i < to; i++) {
                    // A container's own length is its seventh word.
                    uint32_t own = 0;
                    std::span<const uint8_t> bytes;
                    if (std::memcmp(data + i, "DXBC", 4) == 0) {
                        std::memcpy(&own, data + i + 24, sizeof own);
                        if (own < 32 || own > std::min(size - i, LONGEST)) continue;
                        bytes = {data + i, own};
                    } else if (opens(data + i)) {
                        const auto got =
                            hle::zlib::inflate_raw(data + i, std::min(size - i, LONGEST), room.data(), room.size());
                        if (!got || *got < 32) continue;
                        std::memcpy(&own, room.data() + 24, sizeof own);
                        if (own != *got) continue;
                        bytes = {room.data(), own};
                    } else {
                        continue;
                    }
                    streams.fetch_add(1, std::memory_order_relaxed);
                    std::string name = hex(blake3_hash(bytes)).substr(0, 16);
                    if (!wanted.contains(name)) continue;
                    std::lock_guard g(lock);
                    out->try_emplace(std::move(name), bytes.begin(), bytes.end());
                }
            }
        };
        std::vector<std::thread> threads;
        for (unsigned i = std::max(1u, core::processors()); i > 1; i--) threads.emplace_back(work);
        work();
        for (auto& t : threads) t.join();
        logf(Level::Info, TARGET, "pipeline list: read for shaders file={} shaders_in_it={} wanted={} found={}",
             archive.filename().string(), streams.load(), wanted.size(), out->size());
        UnmapViewOfFile(data);
    }
    if (mapping != nullptr) CloseHandle(mapping);
    CloseHandle(file);
    return out;
}

}  // namespace vicious::gpu::pipeline
