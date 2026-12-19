// The console's DirectStorage (dstorage.cpp) and its decoded-result store
// (dstore.cpp): what the two share.
#pragma once

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "hle/registry.h"

namespace vicious::hle::dstorage {

// A read request as the title builds it (DSTORAGE_REQUEST), 0x48 bytes.
struct Request {
    uint64_t options;
    // An address, or with kPageDestination an array of 64 KiB page numbers
    // (such a request fails).
    void* destination;
    // With kPageDestination, the low 16 bits are where in the first page
    // the destination starts.
    uint64_t page_offset;
    uint32_t destination_size;
    // Our file object, or with kMemorySource an address.
    const void* source;
    uint64_t offset;
    uint32_t source_size;
    // Compressed size between two decompression stages.
    uint32_t intermediate_size;
    // Matched by cancellation; the title leaves it 0.
    uint64_t tag;
    const char* name;
};
static_assert(sizeof(Request) == 0x48);
static_assert(offsetof(Request, destination_size) == 0x18);
static_assert(offsetof(Request, source) == 0x20);
static_assert(offsetof(Request, source_size) == 0x30);
static_assert(offsetof(Request, name) == 0x40);

// Request options (DSTORAGE_REQUEST_OPTIONS). Bits 5-20 select a swizzle,
// bit 23 a source in physical pages: the title's packages need neither, so
// requests with them fail.
inline constexpr uint64_t kZlib = 1;
// Bits 1-4: decode BCPack data of this BC format number (0: none).
inline constexpr uint64_t kBcpack = 0xFull << 1;
// The destination is physical pages: such a request fails, said once.
inline constexpr uint64_t kPageDestination = 1ull << 21;
inline constexpr uint64_t kMemorySource = 1ull << 22;

namespace store {

// A file the title opened, as the store tells it apart: its path as the
// title gave it (lower case), its size and its modification time.
struct FileId {
    std::string path;
    uint64_t path_hash;
    uint64_t size;
    uint64_t time;
};

// The id of `file`, opened at `path` (UTF-8); none if its size and time
// cannot be read.
std::optional<FileId> file_id(const std::string& path, HANDLE file);

// Keeps decoded results in `dir` (a folder of the cache) across runs; read
// on a thread of its own, nothing served until it is.
void open(const std::wstring& dir);

// VICIOUS_DSTORAGE_CACHE_CHECK=1, diagnostics builds: a hit is decoded as
// well and the two compared.
bool check();

constexpr size_t kKey = 48;
struct Key {
    uint8_t bytes[kKey];
    bool operator==(const Key& o) const;
};

// A stored result read back: the bytes, in a buffer given back to the
// reading thread when this goes.
class Stored {
public:
    Stored(std::vector<uint8_t> record, size_t start, size_t end) : record_(std::move(record)), start_(start), end_(end) {}
    Stored(Stored&&) = default;
    Stored& operator=(Stored&&) = default;
    ~Stored();
    const uint8_t* data() const { return record_.data() + start_; }
    size_t size() const { return end_ - start_; }

private:
    std::vector<uint8_t> record_;
    size_t start_, end_;
};

// Decoded bytes held for the writer; their room in its queue is given back
// when they go.
class Kept {
public:
    explicit Kept(std::vector<uint8_t> bytes) : bytes_(std::move(bytes)) {}
    Kept(Kept&& o) noexcept : bytes_(std::move(o.bytes_)) { o.bytes_.clear(); }
    Kept& operator=(Kept&& o) noexcept;
    ~Kept();
    const std::vector<uint8_t>& bytes() const { return bytes_; }

private:
    std::vector<uint8_t> bytes_;
};

// A request the store could serve or keep.
class Wanted {
public:
    Wanted(const Key& key, const FileId* file) : key_(key), file_(file) {}
    // The stored result, checked, if there is one.
    std::optional<Stored> get() const;
    // VICIOUS_DSTORAGE_HIT_DIRECT: the stored result read straight into
    // `out` (room for `room` bytes) and checked there: its length, or none
    // (not stored, longer than `room`, or bad; part of `out` may be written).
    std::optional<size_t> get_into(uint8_t* out, size_t room) const;
    // A copy of `bytes` for the writer, if its queue has room for them.
    std::optional<Kept> keep(const uint8_t* bytes, size_t len) const;
    // Hands a request's decoded bytes (its decode and destination done) to
    // the writer.
    void put(Kept bytes) const;
    // The check's result: the stored bytes against a decode of the same
    // request (none: the decode failed).
    void checked(const Request& request, const uint8_t* stored, size_t len, const std::vector<uint8_t>* decoded) const;
    const Key& key() const { return key_; }

private:
    Key key_;
    const FileId* file_;
};

// The store's interest in a request: a BCPack request (with or without
// zlib) from a file the store can tell apart, while the store is open.
std::optional<Wanted> wanted(const Request& request, const FileId* file);

// The key of a request from `file` (for the tests too).
Key key_of(const FileId& file, const Request& request);
// A path in lower case, as the store keys it (Unicode lower case).
std::string lower_path(const std::string& path);
// FNV-1a, 64 bits.
uint64_t fnv(const uint8_t* bytes, size_t len);
// The store's identity: its format and the decoder's source and tables.
std::array<uint8_t, 32> identity();

// The store's line of the diagnostics report.
void report();

}  // namespace store

// The BCPack decoder's tables, its source (the store's identity), and the
// VICIOUS_BCPACK_FIX mode (0 the old reading, 1 report, 2 the console's way:
// the default), and whether its counts are kept (report or 1 set).
struct Builtin {
    const uint8_t* tables;
    size_t tables_len;
    const uint8_t* source;
    size_t source_len;
};
Builtin bcpack_builtin();
int bc7_fix();
bool bc7_fix_counts();

// The order the workers start the reads of one priority class
// (VICIOUS_DSTORAGE_ORDER, read once): true for the oldest batch first and its
// costliest reads first (the default); false (fair) for the queue that has
// started the fewest bytes first.
bool oldest_first();
// What a read is thought to cost a worker, in nanoseconds, for the order of a
// batch's reads.
uint64_t read_cost(const Request& request);

// xcrdapi.dll: DStorageGetFactory.
const Module& module();

}  // namespace vicious::hle::dstorage
