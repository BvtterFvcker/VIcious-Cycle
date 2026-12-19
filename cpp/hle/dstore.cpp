// The decoded-result store (dstorage.h): the bytes a BCPack request with a
// file source decoded to, kept across runs so that the same request again
// is a read of the store and a copy, with no inflate and no BCPack decode.
//
// An entry is keyed by what decides its bytes: the file as the title
// opened it (its path, size and modification time), the source offset and
// size, the size between the zlib and BCPack stages (with zlib), the
// options' decoding bits and the destination size. A request from a memory
// source is never served, and a decode that failed is never stored.
//
// Two files in `dstorage` of the cache: `data.bin`, records appended one
// after another (magic, path length, key, path, decoded bytes), and
// `index.bin`, one fixed record per entry (key, where its data record
// starts, its lengths, the decoded bytes' CRC-32, the record's own CRC-32),
// written after the data record. Both start with the store's identity: a
// magic and the BLAKE3 of the store's format and the BCPack decoder's
// source and tables; another identity empties both. At the start the index
// is read whole: a record whose CRC fails or that points past the data is
// ignored, a torn record at the end and data no record names (a run killed
// while writing) are cut off. A hit reads the record and checks its magic,
// key, path and CRC before it is served; one that fails is dropped from the
// index and decoded again.
//
// Entries are written by one thread from a queue of at most 256 MiB of
// decoded bytes; a result that does not fit is not stored (counted). The
// store stops taking entries at VICIOUS_DSTORAGE_CACHE_GB of data (256 by
// default).
//
// Plain zlib requests of kZlibLeast bytes and up are kept the same way
// (VICIOUS_DSTORAGE_STORE_ZLIB, on unless 0), in a budget of their own:
// VICIOUS_DSTORAGE_ZLIB_GB (8 by default), and none while the drive has less
// than kZlibFree left.
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unordered_map>

#include "hle/common.h"
#include "hle/dstorage.h"
#include "hle/zlib.h"
#include "pipeline/hash.h"

namespace vicious::hle::dstorage::store {
namespace {

constexpr std::string_view kTarget = "dstorage_store";

constexpr uint8_t kMagic[16] = {'v', 'i', 'c', 'i', 'o', 'u', 's', ' ', 'd', 's', 't', 'o', 'r', 'e', 0, 0};
// The layout of the two files.
constexpr uint32_t kFormat = 1;
// Magic and identity.
constexpr uint64_t kHeader = 48;
// Key, data offset, path length, decoded length, decoded CRC, own CRC.
constexpr size_t kIndexRecord = kKey + 8 + 4 + 4 + 4 + 4;
constexpr uint32_t kRecordMagic = 'L' | 'D' << 8 | 'S' << 16 | uint32_t('R') << 24;
// Magic, path length, key.
constexpr size_t kRecordHead = 4 + 4 + kKey;
// Decoded bytes waiting for the writer.
constexpr uint64_t kQueueBytes = 256ull << 20;
// Plain zlib requests: the least size kept, the drive space left alone, and
// how many bytes are written between two looks at that space.
constexpr uint32_t kZlibLeast = 16 * 1024;
constexpr uint64_t kZlibFree = 4ull << 30;
constexpr uint64_t kZlibLook = 64ull << 20;
constexpr uint64_t kDefaultCapGb = 256;
// Largest read or write buffer a thread keeps between requests.
constexpr size_t kScratchRetainCap = 8u << 20;
// Payloads up to this size go in one write with their record's head.
constexpr size_t kWriteMergeMax = 16u << 10;
// Index records read a chunk at a time at the start (about 64 KiB).
constexpr size_t kIndexChunkRecords = 910;

// Not opened yet, being read, serving, or failed to open (nothing served or
// stored).
enum : uint8_t { kOff = 0, kLoading = 1, kReady = 2, kFailed = 3 };
std::atomic<uint8_t> g_state{kOff};
// Cleared when a write fails: nothing more is stored. Full: the cap is
// reached.
std::atomic<bool> g_writing{true};
std::atomic<bool> g_full{false};
// The same for plain zlib requests alone.
std::atomic<bool> g_zlib_full{false};
std::atomic<uint64_t> g_zlib_bytes{0};
std::atomic<uint64_t> g_pending{0};

// Counts since the last report (the last two are the store's size).
std::atomic<uint64_t> g_hits{0}, g_hit_bytes{0}, g_misses{0}, g_bad{0}, g_memory{0}, g_unready{0}, g_unknown_file{0},
    g_stored{0}, g_stored_bytes{0}, g_duplicates{0}, g_dropped{0}, g_over_cap{0}, g_checked{0}, g_different{0},
    g_entries{0}, g_data_end{0};

struct KeyHash {
    size_t operator()(const Key& k) const {
        uint64_t h = 0;
        for (size_t i = 0; i < kKey; i += 8) {
            uint64_t w;
            std::memcpy(&w, k.bytes + i, 8);
            h = (h << 5 | h >> 59) ^ w;
            h *= 0x517cc1b727220a95ull;
        }
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccdull;
        h ^= h >> 33;
        return size_t(h);
    }
};

struct Loc {
    uint64_t offset;
    uint32_t path_len;
    uint32_t len;
    uint32_t crc;
    uint64_t record_len() const { return kRecordHead + uint64_t(path_len) + len; }
    bool operator==(const Loc& o) const {
        return offset == o.offset && path_len == o.path_len && len == o.len && crc == o.crc;
    }
};

using IndexMap = std::unordered_map<Key, Loc, KeyHash>;

uint32_t le32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// Whether a key is a plain zlib request's (its decoding bits, see key_of).
bool plain_zlib(const Key& key) { return le32(key.bytes + 44) == uint32_t(kZlib); }

bool zlib_kept() {
    static const bool on = [] {
        const auto v = env_trimmed("VICIOUS_DSTORAGE_STORE_ZLIB");
        return !v || *v != "0";
    }();
    return on;
}

struct Entry {
    Key key;
    std::string path;
    Kept bytes;
};

struct Store {
    std::wstring data;
    uint64_t cap;
    uint64_t zlib_cap;
    // By the exact 48-byte request key: where the entry's data record is.
    std::shared_mutex index_lock;
    IndexMap index;
    std::mutex queue_lock;
    std::deque<Entry> queue;
    std::condition_variable wake;
};

std::atomic<Store*> g_store{nullptr};

// A file call's error as the log writes one: its kind, or the system's text.
struct IoError {
    uint32_t os = 0;
    const char* kind = nullptr;
    std::string text() const { return kind ? std::string(kind) : os_error_text(os); }
};

IoError last_error() { return IoError{GetLastError(), nullptr}; }

uint64_t le64(const uint8_t* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}
void put64(uint8_t* p, uint64_t v) { std::memcpy(p, &v, 8); }
void put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }

uint64_t parse_cap_bytes(const std::optional<std::string>& raw) {
    uint64_t gb = kDefaultCapGb;
    if (raw)
        if (const auto v = parse_unsigned(*raw)) gb = *v;
    return gb > (UINT64_MAX >> 30) ? UINT64_MAX : gb << 30;
}

bool read_all_at(HANDLE file, uint8_t* out, size_t len, uint64_t at, IoError* error = nullptr) {
    while (len) {
        OVERLAPPED ov{};
        ov.Offset = DWORD(at);
        ov.OffsetHigh = DWORD(at >> 32);
        DWORD n = 0;
        const DWORD want = len > 0xFFFFFFFFu ? 0xFFFFFFFFu : DWORD(len);
        if (!ReadFile(file, out, want, &n, &ov)) {
            const DWORD e = GetLastError();
            if (e != ERROR_HANDLE_EOF) {
                if (error) *error = IoError{e, nullptr};
                return false;
            }
            n = 0;
        }
        if (n == 0) {
            if (error) *error = IoError{0, "failed to fill whole buffer"};
            return false;
        }
        out += n;
        len -= n;
        at += n;
    }
    return true;
}

bool write_all_at(HANDLE file, const uint8_t* bytes, size_t len, uint64_t at, IoError* error = nullptr) {
    while (len) {
        OVERLAPPED ov{};
        ov.Offset = DWORD(at);
        ov.OffsetHigh = DWORD(at >> 32);
        DWORD n = 0;
        const DWORD want = len > 0xFFFFFFFFu ? 0xFFFFFFFFu : DWORD(len);
        if (!WriteFile(file, bytes, want, &n, &ov)) {
            if (error) *error = last_error();
            return false;
        }
        if (n == 0) {
            if (error) *error = IoError{0, "failed to write whole buffer"};
            return false;
        }
        bytes += n;
        len -= n;
        at += n;
    }
    return true;
}

bool file_len(HANDLE file, uint64_t& len, IoError& error) {
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size)) {
        error = last_error();
        return false;
    }
    len = uint64_t(size.QuadPart);
    return true;
}

bool set_len(HANDLE file, uint64_t len, IoError& error) {
    FILE_END_OF_FILE_INFO info{};
    info.EndOfFile.QuadPart = LONGLONG(len);
    if (!SetFileInformationByHandle(file, FileEndOfFileInfo, &info, sizeof info)) {
        error = last_error();
        return false;
    }
    return true;
}

// The open data and index files and where each ends.
struct Files {
    HANDLE data = INVALID_HANDLE_VALUE;
    HANDLE index = INVALID_HANDLE_VALUE;
    uint64_t data_end = 0;
    uint64_t index_end = 0;
    Files() = default;
    Files(const Files&) = delete;
    Files& operator=(const Files&) = delete;
    Files(Files&& o) noexcept { *this = std::move(o); }
    Files& operator=(Files&& o) noexcept {
        std::swap(data, o.data);
        std::swap(index, o.index);
        data_end = o.data_end;
        index_end = o.index_end;
        return *this;
    }
    ~Files() {
        if (data != INVALID_HANDLE_VALUE) CloseHandle(data);
        if (index != INVALID_HANDLE_VALUE) CloseHandle(index);
    }
};

std::wstring joined(const std::wstring& dir, const wchar_t* name) {
    std::wstring path = dir;
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/') path += L'\\';
    return path + name;
}

// Opens the two files (emptied if another identity made them) and reads
// the index.
bool load(Store& store, const std::wstring& dir, Files& files, IoError& error) {
    const auto open = [&](const wchar_t* name, HANDLE& out) {
        // A second process does not write the same store.
        out = CreateFileW(joined(dir, name).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
        if (out == INVALID_HANDLE_VALUE) {
            error = last_error();
            return false;
        }
        return true;
    };
    if (!open(L"data.bin", files.data) || !open(L"index.bin", files.index)) return false;
    uint8_t header[kHeader];
    std::memcpy(header, kMagic, 16);
    const auto id = identity();
    std::memcpy(header + 16, id.data(), 32);
    const auto ours = [&](HANDLE file) {
        uint8_t found[kHeader];
        return read_all_at(file, found, kHeader, 0) && std::memcmp(found, header, kHeader) == 0;
    };
    const std::string shown = utf8(dir);
    if (!(ours(files.data) && ours(files.index))) {
        uint64_t had = 0;
        if (!file_len(files.data, had, error) || !set_len(files.data, 0, error) || !set_len(files.index, 0, error) ||
            !write_all_at(files.data, header, kHeader, 0, &error) || !write_all_at(files.index, header, kHeader, 0, &error))
            return false;
        log(Level::Info, kTarget,
            "dstorage store: new (another decoder, format or none before) dir=" + shown +
                " emptied_mb=" + std::to_string(had >> 20));
        files.data_end = kHeader;
        files.index_end = kHeader;
        return true;
    }
    uint64_t data_len = 0, index_len = 0;
    if (!file_len(files.data, data_len, error) || !file_len(files.index, index_len, error)) return false;
    const size_t whole = size_t((index_len - kHeader) / kIndexRecord);
    IndexMap map;
    map.reserve(whole);
    uint64_t data_end = kHeader, bad = 0;
    std::vector<uint8_t> chunk((whole < kIndexChunkRecords ? (whole ? whole : 1) : kIndexChunkRecords) * kIndexRecord);
    size_t remaining = whole;
    uint64_t at = kHeader;
    while (remaining > 0) {
        const size_t take = remaining < kIndexChunkRecords ? remaining : kIndexChunkRecords;
        const size_t bytes = take * kIndexRecord;
        if (!read_all_at(files.index, chunk.data(), bytes, at, &error)) return false;
        for (size_t r = 0; r < take; ++r) {
            const uint8_t* record = chunk.data() + r * kIndexRecord;
            const uint32_t own = le32(record + kIndexRecord - 4);
            const Loc loc{le64(record + kKey), le32(record + kKey + 8), le32(record + kKey + 12), le32(record + kKey + 16)};
            const uint64_t end = loc.offset + loc.record_len();
            if (zlib::crc32(0, record, kIndexRecord - 4) != own || loc.offset < kHeader || end < loc.offset ||
                end > data_len) {
                ++bad;
                continue;
            }
            Key key;
            std::memcpy(key.bytes, record, kKey);
            // A later record of a key (one stored again after a bad read) wins.
            map[key] = loc;
            if (end > data_end) data_end = end;
        }
        remaining -= take;
        at += bytes;
    }
    const uint64_t index_end = kHeader + uint64_t(whole) * kIndexRecord;
    if (index_len > index_end && !set_len(files.index, index_end, error)) return false;
    if (data_len > data_end && !set_len(files.data, data_end, error)) return false;
    uint64_t zlib_bytes = 0;
    for (const auto& [key, loc] : map)
        if (plain_zlib(key)) zlib_bytes += loc.record_len();
    g_zlib_bytes.store(zlib_bytes, std::memory_order_relaxed);
    g_entries.store(map.size(), std::memory_order_relaxed);
    g_data_end.store(data_end, std::memory_order_relaxed);
    log(Level::Info, kTarget,
        "dstorage store: read dir=" + shown + " entries=" + std::to_string(map.size()) + " mb=" +
            std::to_string(data_end >> 20) + " cap_gb=" + std::to_string(store.cap >> 30) + " zlib_mb=" +
            std::to_string(zlib_bytes >> 20) + " zlib_cap_gb=" + std::to_string(zlib_kept() ? store.zlib_cap >> 30 : 0) +
            " bad_records=" + std::to_string(bad) + " torn_index_bytes=" + std::to_string(index_len - index_end) +
            " unindexed_data_bytes=" + std::to_string(data_len - data_end));
    {
        std::unique_lock lock(store.index_lock);
        store.index = std::move(map);
    }
    files.data_end = data_end;
    files.index_end = index_end;
    return true;
}

enum class Outcome { Stored, Duplicate, OverCap, ZlibOverCap, Oversized, Failed };

// Whether the drive has room for more plain zlib entries: looked at once every
// kZlibLook bytes written. Called by the writing thread only.
bool zlib_space(const Store& store, uint64_t len) {
    static uint64_t since = kZlibLook;
    static bool room = true;
    since += len;
    if (since >= kZlibLook) {
        since = 0;
        ULARGE_INTEGER left{};
        const std::wstring dir = store.data.substr(0, store.data.find_last_of(L"\\/"));
        room = !GetDiskFreeSpaceExW(dir.c_str(), &left, nullptr, nullptr) || left.QuadPart >= kZlibFree;
    }
    return room;
}

// Appends one entry to `files` and makes it visible in the index, reusing
// `buf` across calls.
Outcome append_entry(Store& store, Files& files, const Entry& entry, std::vector<uint8_t>& buf, IoError& error) {
    {
        std::shared_lock lock(store.index_lock);
        if (store.index.count(entry.key)) return Outcome::Duplicate;
    }
    const auto& bytes = entry.bytes.bytes();
    if (entry.path.size() > 0xFFFFFFFFu || bytes.size() > 0xFFFFFFFFu) return Outcome::Oversized;
    const Loc loc{files.data_end, uint32_t(entry.path.size()), uint32_t(bytes.size()),
                  zlib::crc32(0, bytes.data(), bytes.size())};
    const uint64_t end = files.data_end + loc.record_len();
    if (end < files.data_end || end > store.cap) return Outcome::OverCap;
    const bool plain = plain_zlib(entry.key);
    if (plain && (g_zlib_bytes.load(std::memory_order_relaxed) + loc.record_len() > store.zlib_cap ||
                  !zlib_space(store, loc.record_len())))
        return Outcome::ZlibOverCap;
    const size_t head = kRecordHead + entry.path.size();
    const bool merge = bytes.size() <= kWriteMergeMax;
    buf.resize(merge ? head + bytes.size() : head);
    put32(buf.data(), kRecordMagic);
    put32(buf.data() + 4, loc.path_len);
    std::memcpy(buf.data() + 8, entry.key.bytes, kKey);
    std::memcpy(buf.data() + kRecordHead, entry.path.data(), entry.path.size());
    if (merge && !bytes.empty()) std::memcpy(buf.data() + head, bytes.data(), bytes.size());
    uint8_t record[kIndexRecord];
    std::memcpy(record, entry.key.bytes, kKey);
    put64(record + kKey, loc.offset);
    put32(record + kKey + 8, loc.path_len);
    put32(record + kKey + 12, loc.len);
    put32(record + kKey + 16, loc.crc);
    put32(record + kIndexRecord - 4, zlib::crc32(0, record, kIndexRecord - 4));
    if (!write_all_at(files.data, buf.data(), buf.size(), loc.offset, &error)) return Outcome::Failed;
    if (!merge && !write_all_at(files.data, bytes.data(), bytes.size(), loc.offset + head, &error)) return Outcome::Failed;
    if (!write_all_at(files.index, record, kIndexRecord, files.index_end, &error)) return Outcome::Failed;
    if (buf.capacity() > kScratchRetainCap) std::vector<uint8_t>().swap(buf);
    files.data_end = end;
    files.index_end += kIndexRecord;
    if (plain) g_zlib_bytes.fetch_add(loc.record_len(), std::memory_order_relaxed);
    size_t entries;
    {
        std::unique_lock lock(store.index_lock);
        store.index[entry.key] = loc;
        entries = store.index.size();
    }
    g_stored.fetch_add(1, std::memory_order_relaxed);
    g_stored_bytes.fetch_add(loc.len, std::memory_order_relaxed);
    g_entries.store(entries, std::memory_order_relaxed);
    g_data_end.store(files.data_end, std::memory_order_relaxed);
    return Outcome::Stored;
}

// The writer: appends each queued entry not already stored, data record
// first, then its index record, then makes it visible. Stops after any
// write error.
void write(Store& store, Files files) {
    std::vector<uint8_t> buf;
    for (;;) {
        std::optional<Entry> next;
        {
            std::unique_lock lock(store.queue_lock);
            for (;;) {
                if (!g_writing.load(std::memory_order_acquire)) {
                    store.queue.clear();
                    return;
                }
                if (!store.queue.empty()) {
                    next.emplace(std::move(store.queue.front()));
                    store.queue.pop_front();
                    break;
                }
                store.wake.wait(lock);
            }
        }
        IoError error;
        switch (append_entry(store, files, *next, buf, error)) {
            case Outcome::Stored:
                break;
            case Outcome::Duplicate:
                g_duplicates.fetch_add(1, std::memory_order_relaxed);
                break;
            case Outcome::OverCap:
                if (!g_full.exchange(true, std::memory_order_relaxed))
                    log(Level::Debug, kTarget,
                        "dstorage store: full (VICIOUS_DSTORAGE_CACHE_GB); nothing more is stored cap_gb=" +
                            std::to_string(store.cap >> 30));
                g_over_cap.fetch_add(1, std::memory_order_relaxed);
                break;
            case Outcome::ZlibOverCap:
                if (!g_zlib_full.exchange(true, std::memory_order_relaxed))
                    log(Level::Info, kTarget,
                        "dstorage store: no more plain zlib entries in this run (VICIOUS_DSTORAGE_ZLIB_GB, or the drive "
                        "is nearly full) zlib_mb=" + std::to_string(g_zlib_bytes.load(std::memory_order_relaxed) >> 20));
                g_over_cap.fetch_add(1, std::memory_order_relaxed);
                break;
            case Outcome::Oversized:
                g_dropped.fetch_add(1, std::memory_order_relaxed);
                break;
            case Outcome::Failed: {
                log(Level::Warn, kTarget,
                    "dstorage store: a write failed; nothing more is stored in this run error=" + error.text());
                std::unique_lock lock(store.queue_lock);
                g_writing.store(false, std::memory_order_release);
                store.queue.clear();
                return;
            }
        }
    }
}

// This thread's handle on the data file and its read buffer for hits.
struct Reader {
    std::wstring path;
    HANDLE file = INVALID_HANDLE_VALUE;
    std::vector<uint8_t> scratch;
    ~Reader() {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    HANDLE file_for(const std::wstring& want) {
        if (file == INVALID_HANDLE_VALUE || path != want) {
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
            file = CreateFileW(want.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
            path = file == INVALID_HANDLE_VALUE ? std::wstring() : want;
        }
        return file;
    }
    void give_back(std::vector<uint8_t> buf) {
        if (buf.capacity() <= kScratchRetainCap && buf.capacity() > scratch.capacity()) scratch = std::move(buf);
    }
};

Reader& reader() {
    thread_local Reader r;
    return r;
}


}  // namespace

std::string lower_path(const std::string& path) {
    bool ascii = true;
    for (const char c : path)
        if (static_cast<unsigned char>(c) >= 0x80) ascii = false;
    if (ascii) return ascii_lower(path);
    std::wstring wide = utf16(path);
    const int n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, wide.data(), int(wide.size()), nullptr, 0,
                                nullptr, nullptr, 0);
    if (n <= 0) return ascii_lower(path);
    std::wstring lower(size_t(n), L'\0');
    LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, wide.data(), int(wide.size()), lower.data(), n, nullptr,
                  nullptr, 0);
    return utf8(lower);
}

bool Key::operator==(const Key& o) const { return std::memcmp(bytes, o.bytes, kKey) == 0; }

Stored::~Stored() {
    if (record_.capacity() <= kScratchRetainCap && !record_.empty()) reader().give_back(std::move(record_));
}

Kept::~Kept() { g_pending.fetch_sub(bytes_.size(), std::memory_order_relaxed); }

Kept& Kept::operator=(Kept&& o) noexcept {
    if (this != &o) {
        g_pending.fetch_sub(bytes_.size(), std::memory_order_relaxed);
        bytes_ = std::move(o.bytes_);
        o.bytes_.clear();
    }
    return *this;
}

bool check() {
    static const bool on = [] {
        if (!vicious_hle_diagnostics()) return false;
        wchar_t value[4];
        const DWORD n = GetEnvironmentVariableW(L"VICIOUS_DSTORAGE_CACHE_CHECK", value, 4);
        return n == 1 && value[0] == L'1';
    }();
    return on;
}

uint64_t fnv(const uint8_t* bytes, size_t len) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < len; ++i) h = (h ^ bytes[i]) * 0x100000001b3ull;
    return h;
}

std::optional<FileId> file_id(const std::string& path, HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(file, &info)) return std::nullopt;
    FileId id;
    id.path = lower_path(path);
    id.path_hash = fnv(reinterpret_cast<const uint8_t*>(id.path.data()), id.path.size());
    id.size = uint64_t(info.nFileSizeHigh) << 32 | info.nFileSizeLow;
    id.time = uint64_t(info.ftLastWriteTime.dwHighDateTime) << 32 | info.ftLastWriteTime.dwLowDateTime;
    return id;
}

Key key_of(const FileId& file, const Request& request) {
    Key key{};
    const uint64_t decoding = request.options & (kZlib | kBcpack);
    const uint32_t intermediate = (decoding & kZlib) ? request.intermediate_size : 0;
    const uint64_t words[4] = {file.path_hash, file.size, file.time, request.offset};
    for (size_t i = 0; i < 4; ++i) put64(key.bytes + i * 8, words[i]);
    const uint32_t small[4] = {request.source_size, intermediate, request.destination_size, uint32_t(decoding)};
    for (size_t i = 0; i < 4; ++i) put32(key.bytes + 32 + i * 4, small[i]);
    return key;
}

std::array<uint8_t, 32> identity() {
    pipeline::Hasher hash;
    uint8_t word[8];
    put32(word, kFormat);
    hash.update(word, 4);
    const Builtin b = bcpack_builtin();
    const auto part = [&](const uint8_t* p, size_t n) {
        put64(word, n);
        hash.update(word, 8);
        hash.update(p, n);
    };
    part(b.source, b.source_len);
    part(b.tables, b.tables_len);
    // The console's BC7 reading (the default; VICIOUS_BCPACK_FIX=0 the old
    // one) decodes BC7 otherwise: a store of its own, so a switch between
    // the two never serves the other's blocks.
    if (bc7_fix() == 2) {
        static constexpr char kMode[] = "VICIOUS_BCPACK_FIX=1: BC7 dictionary indices, 32 words";
        part(reinterpret_cast<const uint8_t*>(kMode), sizeof kMode - 1);
    }
    return hash.finish();
}

void open(const std::wstring& dir) {
    static std::once_flag once;
    bool first = false;
    std::call_once(once, [&] { first = true; });
    if (!first) return;
    auto* store = new Store;
    store->data = joined(dir, L"data.bin");
    store->cap = parse_cap_bytes(env_trimmed("VICIOUS_DSTORAGE_CACHE_GB"));
    const auto zlib_gb = env_trimmed("VICIOUS_DSTORAGE_ZLIB_GB");
    store->zlib_cap = zlib_gb ? parse_cap_bytes(zlib_gb) : 8ull << 30;
    g_store.store(store, std::memory_order_release);
    g_state.store(kLoading, std::memory_order_release);
    try {
        std::thread([store, dir] {
            SetThreadDescription(GetCurrentThread(), L"dstorage store");
            Files files;
            IoError error;
            if (load(*store, dir, files, error)) {
                g_state.store(kReady, std::memory_order_release);
                write(*store, std::move(files));
            } else {
                g_state.store(kFailed, std::memory_order_release);
                log(Level::Warn, kTarget,
                    "dstorage store: cannot be opened; nothing is stored or served dir=" + utf8(dir) +
                        " error=" + error.text());
            }
        }).detach();
    } catch (...) {
        g_state.store(kFailed, std::memory_order_release);
    }
}

std::optional<Wanted> wanted(const Request& request, const FileId* file) {
    const bool packed = (request.options & kBcpack) != 0;
    if (!packed && ((request.options & kZlib) == 0 || (request.options & kMemorySource) != 0 ||
                    request.destination_size < kZlibLeast || !zlib_kept()))
        return std::nullopt;
    const uint8_t state = g_state.load(std::memory_order_acquire);
    if (state != kLoading && state != kReady) return std::nullopt;
    if (request.options & kMemorySource) {
        g_memory.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    if (!file) {
        g_unknown_file.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    return Wanted(key_of(*file, request), file);
}

std::optional<Stored> Wanted::get() const {
    if (g_state.load(std::memory_order_acquire) != kReady) {
        g_unready.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    Store* store = g_store.load(std::memory_order_acquire);
    if (!store) return std::nullopt;
    Loc loc;
    {
        std::shared_lock lock(store->index_lock);
        const auto it = store->index.find(key_);
        if (it == store->index.end()) {
            g_misses.fetch_add(1, std::memory_order_relaxed);
            return std::nullopt;
        }
        loc = it->second;
    }
    // Read and checked through this thread's own handle and buffer.
    Reader& r = reader();
    const size_t need = size_t(loc.record_len());
    std::vector<uint8_t> record = std::move(r.scratch);
    r.scratch = {};
    const HANDLE file = r.file_for(store->data);
    if (file == INVALID_HANDLE_VALUE) {
        r.give_back(std::move(record));
        g_unready.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    if (record.size() < need) record.resize(need);
    const bool read = read_all_at(file, record.data(), need, loc.offset);
    const size_t start = kRecordHead + loc.path_len;
    const uint8_t* s = record.data();
    const bool ok = read && le32(s) == kRecordMagic && le32(s + 4) == loc.path_len &&
                    std::memcmp(s + 8, key_.bytes, kKey) == 0 && loc.path_len == file_->path.size() &&
                    std::memcmp(s + kRecordHead, file_->path.data(), loc.path_len) == 0 &&
                    zlib::crc32(0, s + start, need - start) == loc.crc;
    if (ok) {
        g_hits.fetch_add(1, std::memory_order_relaxed);
        g_hit_bytes.fetch_add(loc.len, std::memory_order_relaxed);
        return Stored(std::move(record), start, need);
    }
    r.give_back(std::move(record));
    g_bad.fetch_add(1, std::memory_order_relaxed);
    std::unique_lock lock(store->index_lock);
    const auto it = store->index.find(key_);
    if (it != store->index.end() && it->second == loc) store->index.erase(it);
    return std::nullopt;
}

std::optional<size_t> Wanted::get_into(uint8_t* out, size_t room) const {
    if (g_state.load(std::memory_order_acquire) != kReady) {
        g_unready.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    Store* store = g_store.load(std::memory_order_acquire);
    if (!store) return std::nullopt;
    Loc loc;
    {
        std::shared_lock lock(store->index_lock);
        const auto it = store->index.find(key_);
        if (it == store->index.end()) {
            g_misses.fetch_add(1, std::memory_order_relaxed);
            return std::nullopt;
        }
        loc = it->second;
    }
    if (loc.len > room) return std::nullopt;
    // The record's head and path through this thread's own handle and
    // buffer, its bytes straight into `out`.
    Reader& r = reader();
    const size_t head = kRecordHead + loc.path_len;
    std::vector<uint8_t> record = std::move(r.scratch);
    r.scratch = {};
    const HANDLE file = r.file_for(store->data);
    if (file == INVALID_HANDLE_VALUE) {
        r.give_back(std::move(record));
        g_unready.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    if (record.size() < head) record.resize(head);
    const bool read = read_all_at(file, record.data(), head, loc.offset) &&
                      read_all_at(file, out, loc.len, loc.offset + head);
    const uint8_t* s = record.data();
    const bool ok = read && le32(s) == kRecordMagic && le32(s + 4) == loc.path_len &&
                    std::memcmp(s + 8, key_.bytes, kKey) == 0 && loc.path_len == file_->path.size() &&
                    std::memcmp(s + kRecordHead, file_->path.data(), loc.path_len) == 0 &&
                    zlib::crc32(0, out, loc.len) == loc.crc;
    r.give_back(std::move(record));
    if (ok) {
        g_hits.fetch_add(1, std::memory_order_relaxed);
        g_hit_bytes.fetch_add(loc.len, std::memory_order_relaxed);
        return size_t(loc.len);
    }
    g_bad.fetch_add(1, std::memory_order_relaxed);
    std::unique_lock lock(store->index_lock);
    const auto it = store->index.find(key_);
    if (it != store->index.end() && it->second == loc) store->index.erase(it);
    return std::nullopt;
}

std::optional<Kept> Wanted::keep(const uint8_t* bytes, size_t len) const {
    if (!g_writing.load(std::memory_order_acquire) || g_state.load(std::memory_order_acquire) == kFailed)
        return std::nullopt;
    if (g_full.load(std::memory_order_relaxed) || (plain_zlib(key_) && g_zlib_full.load(std::memory_order_relaxed))) {
        g_over_cap.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    if (g_pending.fetch_add(len, std::memory_order_relaxed) + len > kQueueBytes) {
        g_pending.fetch_sub(len, std::memory_order_relaxed);
        g_dropped.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    return Kept(std::vector<uint8_t>(bytes, bytes + len));
}

void Wanted::put(Kept bytes) const {
    Store* store = g_store.load(std::memory_order_acquire);
    if (!store) return;
    {
        std::unique_lock lock(store->queue_lock);
        if (!g_writing.load(std::memory_order_acquire)) return;
        store->queue.push_back(Entry{key_, file_->path, std::move(bytes)});
    }
    store->wake.notify_one();
}

void Wanted::checked(const Request& request, const uint8_t* stored, size_t len,
                     const std::vector<uint8_t>* decoded) const {
    g_checked.fetch_add(1, std::memory_order_relaxed);
    if (decoded && decoded->size() == len && std::memcmp(decoded->data(), stored, len) == 0) return;
    const uint64_t n = g_different.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n > 8 && (n & (n - 1)) != 0) return;
    std::string first = "None";
    if (decoded) {
        first = "Some(None)";
        const size_t common = decoded->size() < len ? decoded->size() : len;
        for (size_t i = 0; i < common; ++i)
            if ((*decoded)[i] != stored[i]) {
                first = "Some(Some(" + std::to_string(i) + "))";
                break;
            }
    }
    log(Level::Warn, kTarget,
        "dstorage store: a stored result differs from its decode mismatches=" + std::to_string(n) +
            " path=" + as_quoted(file_->path) + " offset=" + std::to_string(request.offset) +
            " source_size=" + std::to_string(request.source_size) +
            " destination_size=" + std::to_string(request.destination_size) + " options=" + hex(request.options) +
            " stored=" + std::to_string(len) +
            " decoded=" + (decoded ? "Some(" + std::to_string(decoded->size()) + ")" : std::string("None")) +
            " first_difference=" + first);
}

void report() {
    const auto take = [](std::atomic<uint64_t>& a) { return a.exchange(0, std::memory_order_relaxed); };
    const auto mb = [](uint64_t b) { return fixed(double(b) / 1e6, 1); };
    const char* state = "failed";
    switch (g_state.load(std::memory_order_acquire)) {
        case kOff: state = "off"; break;
        case kLoading: state = "being read"; break;
        case kReady:
            state = g_full.load(std::memory_order_relaxed)          ? "full"
                    : !g_writing.load(std::memory_order_acquire) ? "on, not writing"
                                                                 : "on";
            break;
        default: break;
    }
    std::string line = std::string("dstorage store (") + state + "): requests served " +
                       std::to_string(take(g_hits));
    line += " (" + mb(take(g_hit_bytes)) + " MB), not found " + std::to_string(take(g_misses));
    line += ", bad entries " + std::to_string(take(g_bad));
    line += ", not looked up: memory source " + std::to_string(take(g_memory));
    line += ", store not read yet " + std::to_string(take(g_unready));
    line += ", file not known " + std::to_string(take(g_unknown_file));
    line += "; stored " + std::to_string(take(g_stored));
    line += " (" + mb(take(g_stored_bytes)) + " MB), already stored " + std::to_string(take(g_duplicates));
    line += ", not stored: writer's queue full " + std::to_string(take(g_dropped));
    line += ", over the cap " + std::to_string(take(g_over_cap));
    line += "; in the store " + std::to_string(g_entries.load(std::memory_order_relaxed)) + " entries, " +
            fixed(double(g_data_end.load(std::memory_order_relaxed)) / 1e9, 2) + " GB";
    line += "; checked " + std::to_string(take(g_checked));
    line += ", different " + std::to_string(take(g_different));
    log(Level::Debug, kTarget, line);
}

}  // namespace vicious::hle::dstorage::store
