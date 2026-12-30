// XGameSave: the user's game saves, kept on the host under the title's data
// directory, next to persistent local storage (the "saves" folder beside it),
// never in the cache. A provider is a folder per user and service
// configuration, a container a folder in it.
//
// An update is all or nothing, as documented: each one writes a complete new
// version of the container (v<N>.new, unchanged blobs hard-linked from the
// previous version), flushed to disk, and one directory rename commits it
// (v<N>); the highest committed version is the container. A crash leaves the
// old version or the new one, never a mix; leftovers are removed on sight.
// Deleting a container renames it away first.
//
// Names are exact: a version's manifest holds the container's name, its
// display name and the blob names (blob i is the file i), so case,
// characters the host forbids, reserved device names and length never reach
// a file name. A container's folder is its name made safe (and shortened)
// plus a hash of the exact name, so names differing only in case get
// different folders. Offline there is no cloud copy, so nothing ever needs a
// sync.
//
// An update is written by a thread of our own (the title's call
// would last until the disk has it): one after another in the
// order they were handed in, and the title's call is over only when its version
// is on disk. Every other operation waits for the updates handed in before it,
// so a save just made is what is read back, and so does the process's end.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "core/patient.h"
#include "hle/common.h"
#include "hle/placement.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/storage.h"
#include "hle/threadname.h"
#include "hle/xasync.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {

namespace {

namespace fs = std::filesystem;

constexpr const char* kTarget = "xgamesave";

constexpr Guid kProvider{0x704c3f58, 0xe629, 0x4cc2, {0xb1, 0x97, 0x30, 0x51, 0x1b, 0x99, 0x6f, 0xe2}};
// As the title (2026) asks for it; every slot it calls takes the public
// API's arguments in the same order as under the provider's own id (older
// titles).
constexpr Guid kIid2026{0x1bfff3af, 0xf14a, 0x40a3, {0x8e, 0x35, 0x9a, 0xda, 0x90, 0x65, 0x93, 0xf9}};

// The public API's error codes.
constexpr HRESULT kInvalidContainerName = int32_t(0x80830001u);
constexpr HRESULT kNoAccess = int32_t(0x80830002u);
constexpr HRESULT kOutOfLocalStorage = int32_t(0x80830003u);
constexpr HRESULT kUpdateTooBig = int32_t(0x80830005u);
constexpr HRESULT kQuotaExceeded = int32_t(0x80830006u);
constexpr HRESULT kBufferTooSmall = int32_t(0x80830007u);
constexpr HRESULT kBlobNotFound = int32_t(0x80830008u);

// Per user and title, as documented.
constexpr uint64_t kQuota = uint64_t(256) << 20;
// What one update may write in all, as documented.
constexpr size_t kMaxUpdate = size_t(16) << 20;
constexpr const wchar_t* kManifest = L"manifest";
// Say how many blobs, before manifest exist. Manifest cut clean at name end still read whole: count tell.
constexpr const wchar_t* kParts = L"parts";
// Readable part of a container's folder name, at most.
constexpr size_t kReadable = 100;
// The only user (as the user area gives it).
constexpr uint64_t kXuid = 0x0009000000000001ull;

// Every save operation, so none sees another's half-made version. Taken by
// `Saves` but for the writing itself.
std::mutex g_saves;

// ---- the save thread ----

// Runs what it is handed on one thread, in the order it came.
class Writer {
public:
    void hand(void* context, void(__stdcall* run)(void*, bool)) {
        std::unique_lock guard(lock_);
        if (!started_) {
            try {
                std::thread([this] { work(); }).detach();
                started_ = true;
            } catch (const std::system_error&) {
                // No thread to be had: here, as nothing is waiting before it.
                guard.unlock();
                run(context, false);
                return;
            }
        }
        waiting_.push_back({context, run});
        ++handed_;
        guard.unlock();
        wake_.notify_one();
    }
    // Until what was handed in before this call is done, `ms` at most.
    bool settled(uint32_t ms = UINT32_MAX) {
        std::unique_lock guard(lock_);
        const uint64_t all = handed_;
        const auto over = [&] { return done_ >= all; };
        if (over() || GetCurrentThreadId() == thread_) return true;
        if (ms != UINT32_MAX) return rest_.wait_for(guard, std::chrono::milliseconds(ms), over);
        rest_.wait(guard, over);
        return true;
    }

private:
    struct Work {
        void* context;
        void(__stdcall* run)(void*, bool);
    };
    void work() {
        SetThreadDescription(GetCurrentThread(), L"vicious saves");
        constexpr std::string_view name = "vicious saves";
        thread_name(name.data(), name.size());
        placement::bulk_thread("saves");
        std::unique_lock guard(lock_);
        thread_ = GetCurrentThreadId();
        for (;;) {
            wake_.wait(guard, [&] { return !waiting_.empty(); });
            const Work next = waiting_.front();
            waiting_.pop_front();
            guard.unlock();
            next.run(next.context, false);
            guard.lock();
            ++done_;
            rest_.notify_all();
        }
    }
    std::mutex lock_;
    std::condition_variable wake_, rest_;
    std::deque<Work> waiting_;
    uint64_t handed_ = 0, done_ = 0;
    bool started_ = false;
    DWORD thread_ = 0;
};

Writer& writer() {
    static Writer* w = new Writer;  // its thread outlives static destruction
    return *w;
}

// The saves as they are with every update handed in before: for all but the
// writing of one.
struct Saves {
    std::unique_lock<std::mutex> lock;
    Saves() {
        writer().settled();
        lock = std::unique_lock(g_saves);
    }
};

// ---- host files ----

// A failed host file operation: its Windows code, or a kind and text of ours.
struct IoError {
    enum Kind { kOther, kNotFound, kStorageFull, kInvalidData };
    Kind kind = kOther;
    uint32_t os = 0;
    std::string text;

    static IoError from(uint32_t code) {
        IoError e;
        e.os = code;
        switch (code) {
            case ERROR_FILE_NOT_FOUND:
            case ERROR_PATH_NOT_FOUND:
            case ERROR_INVALID_DRIVE:
            case ERROR_BAD_NETPATH:
            case ERROR_BAD_NET_NAME:
                e.kind = kNotFound;
                break;
            case ERROR_DISK_FULL:
            case ERROR_HANDLE_DISK_FULL:
                e.kind = kStorageFull;
                break;
            default:
                break;
        }
        return e;
    }
    static IoError invalid_data(std::string text) { return {kInvalidData, 0, std::move(text)}; }
    static IoError other(std::string text) { return {kOther, 0, std::move(text)}; }
    std::string shown() const { return os ? os_error_text(os) : text; }
};

[[noreturn]] void fail(uint32_t code) { throw IoError::from(code); }
[[noreturn]] void fail_last() { fail(GetLastError()); }
void check(const std::error_code& ec) {
    if (ec) fail(uint32_t(ec.value()));
}

std::string shown(const fs::path& p) { return utf8(p.native()); }

class Handle {
public:
    explicit Handle(HANDLE h) : h_(h) {}
    ~Handle() {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return h_; }

private:
    HANDLE h_;
};

constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

std::vector<uint8_t> read_file(const fs::path& p) {
    Handle f(CreateFileW(p.c_str(), GENERIC_READ, kShareAll, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (f.get() == INVALID_HANDLE_VALUE) fail_last();
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(f.get(), &size)) fail_last();
    std::vector<uint8_t> out(size_t(size.QuadPart));
    size_t at = 0;
    while (at < out.size()) {
        DWORD got = 0;
        const DWORD want = DWORD(std::min<size_t>(out.size() - at, 1u << 30));
        if (!ReadFile(f.get(), out.data() + at, want, &got, nullptr)) fail_last();
        if (got == 0) break;
        at += got;
    }
    out.resize(at);
    return out;
}

// Other programs read the saves too: a virus scanner or the search indexer
// opens each file just written, and Windows refuses to move or remove a
// folder while any file in it is open, whatever its sharing. `step` (true: no
// error) is tried again until the file is let go, 30 s at most (a save has a
// thread of its own, so only later saves wait for it). Where that was not
// enough once, the folder is likely closed to us for good: 3 s from then on.
template <typename F>
bool patiently(const fs::path& p, F step) {
    static std::atomic<uint32_t> most{30000};
    uint32_t waited = 0;
    if (!core::patiently(most.load(std::memory_order_relaxed), waited, step)) {
        const DWORD e = GetLastError();
        if (waited != 0) most.store(3000, std::memory_order_relaxed);
        SetLastError(e);
        return false;
    }
    if (waited != 0)
        log(Level::Info, kTarget, "saves: waited " + std::to_string(waited) + " ms for another program to let go of " + shown(p));
    return true;
}

// Created (or emptied), written whole and flushed to disk.
void write_file(const fs::path& p, const uint8_t* data, size_t len) {
    HANDLE made = INVALID_HANDLE_VALUE;
    if (!patiently(p, [&] {
            made = CreateFileW(p.c_str(), GENERIC_WRITE, kShareAll, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                               nullptr);
            return made != INVALID_HANDLE_VALUE;
        }))
        fail_last();
    Handle f(made);
    size_t at = 0;
    while (at < len) {
        DWORD put = 0;
        const DWORD want = DWORD(std::min<size_t>(len - at, 1u << 30));
        if (!WriteFile(f.get(), data + at, want, &put, nullptr)) fail_last();
        at += put;
    }
    if (!FlushFileBuffers(f.get())) fail_last();
}

void remove_tree(const fs::path& p) {
    std::error_code ec;
    patiently(p, [&] {
        ec.clear();
        fs::remove_all(p, ec);
        if (ec) SetLastError(DWORD(ec.value()));
        return !ec;
    });
    check(ec);
}
void remove_all_quietly(const fs::path& p) {
    std::error_code ec;
    fs::remove_all(p, ec);
}

void create_dirs(const fs::path& p) {
    std::error_code ec;
    fs::create_directories(p, ec);
    check(ec);
}

void move_replacing(const fs::path& from, const fs::path& to) {
    if (!patiently(to, [&] { return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0; }))
        fail_last();
}

struct Entry {
    std::wstring name;
    bool dir;  // a directory, links not followed
};

// A folder's entries; throws (not found and others) as the folder fails.
std::vector<Entry> list_dir(const fs::path& dir) {
    WIN32_FIND_DATAW data;
    const HANDLE find = FindFirstFileW((dir / L"*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) fail_last();
    std::vector<Entry> out;
    do {
        const std::wstring_view name(data.cFileName);
        if (name == L"." || name == L"..") continue;
        const DWORD a = data.dwFileAttributes;
        out.push_back({std::wstring(name), (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT)});
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return out;
}

struct Meta {
    bool dir = false;
    uint64_t size = 0;
    FILETIME written{};
};

std::optional<Meta> meta(const fs::path& p, uint32_t* error = nullptr) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &data)) {
        if (error) *error = GetLastError();
        return std::nullopt;
    }
    return Meta{(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0,
                uint64_t(data.nFileSizeHigh) << 32 | data.nFileSizeLow, data.ftLastWriteTime};
}

bool is_dir(const fs::path& p) {
    const auto m = meta(p);
    return m && m->dir;
}

bool ends_with(std::string_view s, std::string_view tail) {
    return s.size() >= tail.size() && s.substr(s.size() - tail.size()) == tail;
}

bool valid_utf8(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        const uint8_t c = uint8_t(s[i]);
        // The bytes that follow this one; 9: no byte a character starts with.
        const size_t n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : 9;
        if (n == 9 || (n == 1 && c < 0xc2) || i + n >= s.size()) return false;
        uint32_t cp = n == 0 ? c : n == 1 ? c & 0x1f : n == 2 ? c & 0x0f : c & 0x07;
        for (size_t k = 1; k <= n; ++k) {
            const uint8_t d = uint8_t(s[i + k]);
            if ((d >> 6) != 2) return false;
            cp = cp << 6 | (d & 0x3f);
        }
        if ((n == 2 && cp < 0x800) || (n == 3 && (cp < 0x10000 || cp > 0x10ffff)) || (cp >= 0xd800 && cp <= 0xdfff))
            return false;
        i += n + 1;
    }
    return true;
}

// ---- names ----

// `name` as a file name: letters, digits, '-' and '_' stay, every other byte
// becomes %XX. The result never contains a dot.
std::string file_name(std::string_view name) {
    std::string out;
    for (const char ch : name) {
        const uint8_t b = uint8_t(ch);
        if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') || b == '-' || b == '_') {
            out += ch;
        } else {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", b);
            out += hex;
        }
    }
    return out;
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Two characters as a hex byte, as an unsigned parse takes them (a leading
// '+' allowed).
std::optional<uint8_t> hex_byte(char a, char b) {
    if (a == '+') {
        const int d = hex_digit(b);
        if (d < 0) return std::nullopt;
        return uint8_t(d);
    }
    const int hi = hex_digit(a), lo = hex_digit(b);
    if (hi < 0 || lo < 0) return std::nullopt;
    return uint8_t(hi << 4 | lo);
}

// The name behind a file name from file_name(); none for other files.
std::optional<std::string> decode(const std::string& file) {
    if (file.find('.') != std::string::npos) return std::nullopt;
    std::string out;
    for (size_t i = 0; i < file.size(); ++i) {
        if (file[i] == '%') {
            if (i + 2 >= file.size()) return std::nullopt;
            const auto b = hex_byte(file[i + 1], file[i + 2]);
            if (!b) return std::nullopt;
            out += char(*b);
            i += 2;
        } else {
            out += file[i];
        }
    }
    if (!valid_utf8(out)) return std::nullopt;
    return out;
}

// The container's folder: its name made safe, cut short, then '~' and a hash
// of the exact name (64-bit FNV-1a, stable across builds).
fs::path container_dir(const fs::path& root, std::string_view name) {
    uint64_t hash = 0xcbf29ce484222325ull;
    for (const char c : name) hash = (hash ^ uint8_t(c)) * 0x100000001b3ull;
    std::string readable = file_name(name);
    if (readable.size() > kReadable) readable.resize(kReadable);  // ASCII only
    char tail[24];
    std::snprintf(tail, sizeof tail, "~%016llx", static_cast<unsigned long long>(hash));
    return root / utf16(readable + tail);
}

bool alnum(uint8_t b) { return (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9'); }

// Documented: the path part (up to the last '/') letters, digits, '_' and
// '/'; the file part letters, digits, '_', '.' and '-', not empty, not ending
// in '.', no ".."; 256 characters at most.
bool valid_container(std::string_view name) {
    const size_t slash = name.rfind('/');
    const std::string_view path = slash == std::string_view::npos ? std::string_view() : name.substr(0, slash);
    const std::string_view file = slash == std::string_view::npos ? name : name.substr(slash + 1);
    if (name.size() > 256) return false;
    for (const char c : path)
        if (!alnum(uint8_t(c)) && c != '_' && c != '/') return false;
    if (file.empty() || file.back() == '.' || file.find("..") != std::string_view::npos) return false;
    for (const char c : file)
        if (!alnum(uint8_t(c)) && c != '_' && c != '.' && c != '-') return false;
    return true;
}

// ---- versions ----

// A committed version of a container.
struct Version {
    fs::path dir;
    uint64_t number = 0;
    // The highest version number in the container, readable or not: a newer
    // torn version keeps its number, so the next commit goes above it
    // (VICIOUS_SAVE_NEWEST=0: `number`).
    uint64_t highest = 0;
    std::string name;
    std::string display;
    // Blob names; blob i is the file i.
    std::vector<std::string> blobs;

    fs::path blob(size_t i) const { return dir / std::to_wstring(i); }

    std::vector<std::pair<std::string, uint64_t>> sizes() const {
        std::vector<std::pair<std::string, uint64_t>> out;
        for (size_t i = 0; i < blobs.size(); ++i) {
            const auto m = meta(blob(i));
            out.emplace_back(blobs[i], m ? m->size : 0);
        }
        return out;
    }
};

// The manifest: length-prefixed strings (u32 LE): container name, display
// name, then each blob name.
std::vector<uint8_t> manifest(const std::string& name, const std::string& display, const std::vector<std::string>& blobs) {
    std::vector<uint8_t> out;
    auto add = [&](const std::string& s) {
        const uint32_t len = uint32_t(s.size());
        for (int k = 0; k < 4; ++k) out.push_back(uint8_t(len >> (8 * k)));
        out.insert(out.end(), s.begin(), s.end());
    };
    add(name);
    add(display);
    for (const auto& b : blobs) add(b);
    return out;
}

std::optional<std::vector<std::string>> parse_manifest(const std::vector<uint8_t>& bytes) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at < bytes.size()) {
        if (bytes.size() - at < 4) return std::nullopt;
        uint32_t len = 0;
        for (int k = 0; k < 4; ++k) len |= uint32_t(bytes[at + k]) << (8 * k);
        at += 4;
        if (bytes.size() - at < len) return std::nullopt;
        std::string s(reinterpret_cast<const char*>(bytes.data() + at), len);
        if (!valid_utf8(s)) return std::nullopt;
        out.push_back(std::move(s));
        at += len;
    }
    if (out.size() < 2) return std::nullopt;
    return out;
}

// VICIOUS_SAVE_NEWEST: unset / 1, the newest COMPLETE version is picked
// first and only versions older than it are deleted (current_newest()); 0, by
// number alone: the newest numbered version is taken and every older one
// deleted first, so a torn newest version loses the container; report, by
// number, and a line before it when the newest version is not complete (what
// 1 would pick instead).
enum class SaveNewest { Off, Report, On };

SaveNewest save_newest() {
    static const SaveNewest mode = [] {
        const auto v = env_trimmed("VICIOUS_SAVE_NEWEST");
        SaveNewest m = SaveNewest::On;
        if (v && *v == "0") {
            m = SaveNewest::Off;
        } else if (v && *v == "report") {
            m = SaveNewest::Report;
        } else if (v && !v->empty() && *v != "1") {
            log(Level::Warn, kTarget, "saves: VICIOUS_SAVE_NEWEST=" + *v + " is none of 0, 1 and report; 1");
        }
        if (m == SaveNewest::On) {
            log(Level::Info, kTarget,
                "saves (VICIOUS_SAVE_NEWEST): the newest complete version is read; only older versions are removed; a line "
                "for every version passed over as incomplete mode=On");
        } else if (m == SaveNewest::Report) {
            log(Level::Info, kTarget,
                "saves (VICIOUS_SAVE_NEWEST): report: a line when the newest version is not complete; the version is taken "
                "by its number alone mode=Report");
        }
        return m;
    }();
    return mode;
}

// A version number as the newer tree reads it: 'v' and digits, no leading zero.
std::optional<uint64_t> version_number(std::string_view name) {
    if (name.empty() || name[0] != 'v') return std::nullopt;
    const std::string_view digits = name.substr(1);
    if (digits.empty() || digits[0] == '0') return std::nullopt;
    for (const char c : digits)
        if (c < '0' || c > '9') return std::nullopt;
    return parse_unsigned(digits);
}

fs::path version_dir(const fs::path& dir, uint64_t number) { return dir / (L"v" + std::to_wstring(number)); }

struct Complete {
    const char* why = nullptr;  // set when the version is not complete
    std::string name;
    std::string display;
    std::vector<std::string> blobs;
};

bool same_ignoring_ascii_case(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        wchar_t x = a[i], y = b[i];
        if (x >= L'A' && x <= L'Z') x += 32;
        if (y >= L'A' && y <= L'Z') y += 32;
        if (x != y) return false;
    }
    return true;
}

// Version `number`'s manifest names (container, display, blobs) if the
// version is complete: its manifest reads, names this container, and every
// blob file is there; else why not. Reads only; other failures throw.
Complete complete_version(const fs::path& dir, uint64_t number) {
    const fs::path path = version_dir(dir, number);
    std::vector<uint8_t> bytes;
    try {
        bytes = read_file(path / kManifest);
    } catch (const IoError& e) {
        if (e.kind == IoError::kNotFound) return {"no manifest"};
        throw;
    }
    auto names = parse_manifest(bytes);
    if (!names) return {"manifest unreadable"};
    Complete c;
    c.name = (*names)[0];
    c.display = (*names)[1];
    c.blobs.assign(names->begin() + 2, names->end());
    const fs::path expected = container_dir(fs::path(), c.name);
    if (!dir.has_filename() || !same_ignoring_ascii_case(dir.filename().native(), expected.filename().native()))
        return {"manifest names another container"};
    // (No count, or one not readable: older save, taken as it is.)
    try {
        const std::vector<uint8_t> count = read_file(path / kParts);
        const auto parts = parse_unsigned(std::string_view(reinterpret_cast<const char*>(count.data()), count.size()));
        if (parts && *parts != c.blobs.size()) return {"manifest names fewer or more blobs than were written"};
    } catch (const IoError&) {
    }
    for (size_t b = 0; b < c.blobs.size(); ++b) {
        uint32_t error = 0;
        const auto m = meta(path / std::to_wstring(b), &error);
        if (m && !m->dir) continue;
        if (m) return {"a blob is not a file"};
        if (IoError::from(error).kind == IoError::kNotFound) return {"a blob is missing"};
        fail(error);
    }
    return c;
}

// The newest complete committed version; versions older than it, and
// unfinished ones (v<n>.new), are removed; newer versions that are not
// complete are left on disk (a line for each) and keep their number
// (Version::highest). With none complete, the newest whose manifest reads,
// and nothing is removed: what is left of the save can still be read.
std::optional<Version> current_newest(const fs::path& dir) {
    std::vector<uint64_t> committed;
    uint64_t highest = 0;
    for (const Entry& e : list_dir(dir)) {
        const std::string file = utf8(e.name);
        if (const auto n = version_number(file)) {
            highest = std::max(highest, *n);
            if (e.dir) committed.push_back(*n);
        } else if (ends_with(file, ".new") && version_number(std::string_view(file).substr(0, file.size() - 4))) {
            remove_all_quietly(dir / e.name);
        }
    }
    std::sort(committed.begin(), committed.end(), std::greater<>());
    for (size_t i = 0; i < committed.size(); ++i) {
        const uint64_t number = committed[i];
        Complete found = complete_version(dir, number);
        if (found.why) {
            log(Level::Warn, kTarget,
                "saves (VICIOUS_SAVE_NEWEST): a version passed over as incomplete (left on disk); an older one is tried "
                "container=" +
                    shown(dir) + " version=" + std::to_string(number) + " why=" + as_quoted(found.why));
            continue;
        }
        for (size_t k = i + 1; k < committed.size(); ++k) remove_all_quietly(version_dir(dir, committed[k]));
        if (i > 0)
            log(Level::Warn, kTarget,
                "saves (VICIOUS_SAVE_NEWEST): read the newest complete version, not the newest container=" + shown(dir) +
                    " version=" + std::to_string(number) + " newer_incomplete=" + std::to_string(i));
        return Version{version_dir(dir, number), number, highest, std::move(found.name), std::move(found.display),
                       std::move(found.blobs)};
    }
    if (highest == 0) return std::nullopt;
    for (const uint64_t number : committed) {
        std::optional<std::vector<std::string>> names;
        try {
            names = parse_manifest(read_file(version_dir(dir, number) / kManifest));
        } catch (const IoError&) {
        }
        if (!names) continue;
        log(Level::Warn, kTarget,
            "saves (VICIOUS_SAVE_NEWEST): no version is complete; the newest that names its parts is read container=" +
                shown(dir) + " version=" + std::to_string(number));
        return Version{version_dir(dir, number), number, highest, std::move((*names)[0]), std::move((*names)[1]),
                       std::vector<std::string>(names->begin() + 2, names->end())};
    }
    log(Level::Warn, kTarget, "saves (VICIOUS_SAVE_NEWEST): no complete committed version container=" + shown(dir));
    throw IoError::invalid_data("no complete committed save version");
}

bool is_complete(const fs::path& dir, uint64_t number) {
    try {
        return !complete_version(dir, number).why;
    } catch (const IoError&) {
        return false;
    }
}

// VICIOUS_SAVE_NEWEST=report: before a version is taken by its number, says
// whether the newest is complete and, if not, which version 1 would read.
// Reads only.
void report_newest(const fs::path& dir) {
    std::vector<uint64_t> committed;
    try {
        for (const Entry& e : list_dir(dir))
            if (e.dir)
                if (const auto n = version_number(utf8(e.name))) committed.push_back(*n);
    } catch (const IoError&) {
        return;
    }
    std::sort(committed.begin(), committed.end(), std::greater<>());
    if (committed.empty()) return;
    const uint64_t newest = committed[0];
    if (is_complete(dir, newest)) return;
    std::optional<uint64_t> would;
    for (size_t k = 1; k < committed.size() && !would; ++k)
        if (is_complete(dir, committed[k])) would = committed[k];
    log(Level::Warn, kTarget,
        "saves (VICIOUS_SAVE_NEWEST=report): the newest version is not complete; taken by its number it is read and every "
        "older one deleted, VICIOUS_SAVE_NEWEST=1 would read would_read container=" +
            shown(dir) + " newest=" + std::to_string(newest) + " would_read=" +
            (would ? "Some(" + std::to_string(*would) + ")" : std::string("None")) +
            " older_versions_deleted=" + std::to_string(committed.size() - 1));
}

// The container's newest committed version, if any. Removes what a crash
// left: unfinished versions and older ones.
std::optional<Version> current(const fs::path& dir) {
    switch (save_newest()) {
        case SaveNewest::On:
            return current_newest(dir);
        case SaveNewest::Report:
            report_newest(dir);
            break;
        case SaveNewest::Off:
            break;
    }
    std::vector<uint64_t> committed;
    for (const Entry& e : list_dir(dir)) {
        const std::string file = utf8(e.name);
        if (ends_with(file, ".new")) {
            remove_tree(dir / e.name);
        } else if (!file.empty() && file[0] == 'v') {
            if (const auto n = parse_unsigned(std::string_view(file).substr(1))) committed.push_back(*n);
        }
    }
    std::sort(committed.begin(), committed.end());
    if (committed.empty()) return std::nullopt;
    const uint64_t number = committed.back();
    for (size_t k = 0; k + 1 < committed.size(); ++k) remove_tree(version_dir(dir, committed[k]));
    const fs::path version = version_dir(dir, number);
    auto names = parse_manifest(read_file(version / kManifest));
    if (!names) throw IoError::invalid_data("bad save manifest");
    Version v;
    v.dir = version;
    v.number = number;
    v.highest = number;
    v.name = (*names)[0];
    v.display = (*names)[1];
    v.blobs.assign(names->begin() + 2, names->end());
    return v;
}

// The version of container `name` in `dir`; none for a missing container or
// another name that hashes alike.
std::optional<Version> current_named(const fs::path& dir, const std::string& name) {
    std::optional<Version> v;
    try {
        v = current(dir);
    } catch (const IoError& e) {
        if (e.kind == IoError::kNotFound) return std::nullopt;
        throw;
    }
    if (v && v->name != name) return std::nullopt;
    return v;
}

// A blob of a new version: new data, or the previous version's file.
struct Source {
    const std::vector<uint8_t>* data = nullptr;
    fs::path kept;
};
using Blobs = std::vector<std::pair<std::string, Source>>;

// Writes version `number` of the container in `dir` and commits it.
void commit(const fs::path& dir, uint64_t number, const std::string& name, const std::string& display, const Blobs& blobs) {
    const fs::path staged = dir / (L"v" + std::to_wstring(number) + L".new");
    std::error_code ec;
    if (fs::exists(staged, ec)) remove_tree(staged);
    create_dirs(staged);
    for (size_t i = 0; i < blobs.size(); ++i) {
        const fs::path path = staged / std::to_wstring(i);
        const Source& source = blobs[i].second;
        if (source.data) {
            write_file(path, source.data->data(), source.data->size());
        } else if (!CreateHardLinkW(path.c_str(), source.kept.c_str(), nullptr)) {
            // Files are never changed in place, so sharing one is safe.
            if (!CopyFileW(source.kept.c_str(), path.c_str(), FALSE)) fail_last();
        }
    }
    std::vector<std::string> names;
    for (const auto& b : blobs) names.push_back(b.first);
    const std::string parts = std::to_string(names.size());
    write_file(staged / kParts, reinterpret_cast<const uint8_t*>(parts.data()), parts.size());
    const auto m = manifest(name, display, names);
    write_file(staged / kManifest, m.data(), m.size());
    move_replacing(staged, version_dir(dir, number));
}

std::optional<fs::path> migrate(const fs::path& root, const std::string& name, const fs::path& old);

// The containers under a provider's root, by exact name; containers in the
// old one-file-per-blob layout are converted first.
std::vector<std::pair<std::string, fs::path>> containers(const fs::path& root) {
    std::vector<std::pair<std::string, fs::path>> out;
    std::vector<Entry> entries;
    try {
        entries = list_dir(root);
    } catch (const IoError&) {
        return out;
    }
    for (const Entry& e : entries) {
        const fs::path path = root / e.name;
        const std::string file = utf8(e.name);
        if (!is_dir(path)) continue;
        if (ends_with(file, ".gone")) {
            remove_all_quietly(path);
        } else if (file.find('~') != std::string::npos) {
            try {
                if (auto v = current(path)) out.emplace_back(std::move(v->name), path);
            } catch (const IoError& e) {
                // Left out of the title's list, and said once a folder.
                static std::set<fs::path> said;  // (under g_saves)
                if (said.insert(path).second)
                    log(Level::Warn, kTarget, "saves: a save folder that cannot be read is left out dir=" + shown(path) + " e=" + e.shown());
            }
        } else if (const auto name = decode(file)) {
            if (const auto dir = migrate(root, *name, path)) out.emplace_back(*name, *dir);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Moves a container of the old layout (blob files named by encoded name, a
// .display file) into a committed version, then removes it.
std::optional<fs::path> migrate(const fs::path& root, const std::string& name, const fs::path& old) {
    const fs::path dir = container_dir(root, name);
    try {
        const bool done = current_named(dir, name).has_value();  // a crash after the commit
        if (!done) {
            std::string display;
            try {
                std::vector<uint8_t> bytes = read_file(old / L".display");
                std::string text(bytes.begin(), bytes.end());
                if (valid_utf8(text)) display = std::move(text);
            } catch (const IoError&) {
            }
            std::vector<std::pair<std::string, std::vector<uint8_t>>> blobs;
            for (const Entry& e : list_dir(old)) {
                const std::string file = utf8(e.name);
                if (utf16(file) != e.name) continue;  // not unicode
                const auto blob = decode(file);
                if (!blob) continue;
                try {
                    blobs.emplace_back(*blob, read_file(old / e.name));
                } catch (const IoError&) {
                }
            }
            std::sort(blobs.begin(), blobs.end());
            Blobs sources;
            for (const auto& [n, d] : blobs) sources.push_back({n, Source{&d, {}}});
            commit(dir, 1, name, display, sources);
        }
        remove_tree(old);
    } catch (const IoError&) {
        return std::nullopt;
    }
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "game save: moved to the versioned layout container=" + as_quoted(name));
    return dir;
}

uint64_t used_bytes(const fs::path& root) {
    uint64_t total = 0;
    for (const auto& [name, dir] : containers(root)) {
        try {
            if (const auto v = current_named(dir, name))
                for (const auto& [n, size] : v->sizes()) total += size;
        } catch (const IoError&) {
        }
    }
    return total;
}

// Quota left under a provider's root, or less if the host disk is fuller.
uint64_t remaining(const fs::path& root) {
    const uint64_t used = used_bytes(root);
    return std::min(kQuota > used ? kQuota - used : 0, disk_free(root.native()));
}

// Why an update writing `written` bytes, `replaced` of them over blobs it
// replaces, does not fit: past the per-user quota (`used` bytes kept), or
// past the host disk's `free` bytes, which is not the user's quota (the new
// version is written before the old one goes, so nothing it replaces counts
// there).
std::optional<HRESULT> no_room(uint64_t written, uint64_t replaced, uint64_t used, uint64_t free) {
    if (written > (kQuota > used ? kQuota - used : 0) + replaced) return kQuotaExceeded;
    if (written > free) return kOutOfLocalStorage;
    return std::nullopt;
}

HRESULT io_error(const fs::path& dir, const IoError& e) {
    log(Level::Warn, kTarget, "game save: failed dir=" + shown(dir) + " e=" + e.shown());
    return e.kind == IoError::kStorageFull ? kOutOfLocalStorage : kNoAccess;
}

// ---- handles ----

struct Provider {
    fs::path root;
};
struct Container {
    std::string name;
    fs::path dir;
};
struct Update {
    std::string name;
    fs::path dir;
    std::optional<std::string> display;
    // Blob writes (data) and deletions (none), in order. The data is never
    // changed once here, so a copy of the update shares it.
    std::vector<std::pair<std::string, std::shared_ptr<const std::vector<uint8_t>>>> changes;
};

// The provider for the only user and `config` (the service configuration
// id), under `saves`. An empty id names no configuration, like none: as a
// folder name it would be the user's folder itself, where the other
// configurations' folders are.
std::optional<Provider> open_provider(const fs::path& saves, const std::optional<std::string>& config, HRESULT& error) {
    const std::string c = config && !config->empty() ? *config : "default";
    char user[20];
    std::snprintf(user, sizeof user, "%016llX", static_cast<unsigned long long>(kXuid));
    const fs::path root = saves / utf16(user) / utf16(file_name(c));
    std::error_code ec;
    fs::create_directories(root, ec);
    if (ec) {
        error = kNoAccess;
        return std::nullopt;
    }
    const Saves saves_now;
    containers(root);  // converts old containers now
    return Provider{root};
}

uint64_t provider_remaining(const Provider& p) {
    const Saves saves;
    return remaining(p.root);
}

// Applies the update as one new version of the container.
HRESULT submit(const Update& u) {
    std::lock_guard lock(g_saves);
    std::optional<Version> cur;
    try {
        cur = current(u.dir);
    } catch (const IoError& e) {
        if (e.kind != IoError::kNotFound) return io_error(u.dir, e);
    }
    // Another container's name hashes alike: never mix the two.
    if (cur && cur->name != u.name) return kNoAccess;
    // The blobs after the update: name to new data or the kept file.
    Blobs blobs;
    if (cur)
        for (size_t i = 0; i < cur->blobs.size(); ++i) blobs.push_back({cur->blobs[i], Source{nullptr, cur->blob(i)}});
    for (const auto& [name, data] : u.changes) {
        std::erase_if(blobs, [&](const auto& b) { return b.first == name; });
        if (data) blobs.push_back({name, Source{&*data, {}}});
    }
    std::stable_sort(blobs.begin(), blobs.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    size_t written = 0;
    for (const auto& b : blobs)
        if (b.second.data) written += b.second.data->size();
    if (written > kMaxUpdate) return kUpdateTooBig;
    uint64_t replaced = 0;
    if (cur)
        for (const auto& [n, size] : cur->sizes())
            if (std::any_of(u.changes.begin(), u.changes.end(), [&](const auto& c) { return c.first == n; }))
                replaced += size;
    const fs::path root = u.dir.has_parent_path() ? u.dir.parent_path() : u.dir;
    const uint64_t free = disk_free(root.native());
    if (const auto hr = no_room(written, replaced, used_bytes(root), free)) return *hr;
    const std::string* display = u.display ? &*u.display : cur ? &cur->display : nullptr;
    // (`highest` is `number` but under VICIOUS_SAVE_NEWEST=1.)
    uint64_t number = 1;
    if (cur) {
        const uint64_t top = std::max(cur->highest, cur->number);
        if (top == UINT64_MAX) return io_error(u.dir, IoError::other("save version number overflow"));
        number = top + 1;
    }
    try {
        commit(u.dir, number, u.name, display ? *display : std::string(), blobs);
    } catch (const IoError& e) {
        return io_error(u.dir, e);
    }
    // The old version is garbage now; a crash here leaves it for later.
    if (cur) remove_all_quietly(cur->dir);
    return kOk;
}

// Deletes a container: renamed away (one step), then removed.
HRESULT delete_container(const fs::path& root, const std::string& name) {
    const Saves saves;
    const fs::path dir = container_dir(root, name);
    try {
        if (!current_named(dir, name)) return kOk;
    } catch (const IoError& e) {
        return io_error(dir, e);
    }
    fs::path gone = dir;
    gone += L".gone";
    remove_all_quietly(gone);
    try {
        move_replacing(dir, gone);
    } catch (const IoError& e) {
        return io_error(dir, e);
    }
    remove_all_quietly(gone);
    return kOk;
}

using Read = std::vector<std::pair<std::string, std::vector<uint8_t>>>;

// Reads the named blobs (all of them for none) of a container.
HRESULT read(const Container& c, std::optional<std::vector<std::string>> names, Read& out) {
    const Saves saves;
    std::optional<Version> version;
    try {
        version = current_named(c.dir, c.name);
    } catch (const IoError& e) {
        return io_error(c.dir, e);
    }
    if (!version) return kBlobNotFound;
    const std::vector<std::string> wanted = names ? std::move(*names) : version->blobs;
    for (const auto& name : wanted) {
        const auto at = std::find(version->blobs.begin(), version->blobs.end(), name);
        if (at == version->blobs.end()) return kBlobNotFound;
        try {
            out.emplace_back(name, read_file(version->blob(size_t(at - version->blobs.begin()))));
        } catch (const IoError& e) {
            return io_error(c.dir, e);
        }
    }
    return kOk;
}

// One blob as the public API lays it out: name, size, data.
constexpr size_t kBlob = 24;

// Blobs laid out as the title reads them: the blob array, then each name
// (NUL-terminated) and its data, with pointers `base` plus offset.
std::vector<uint8_t> layout(const Read& blobs, uintptr_t base) {
    std::vector<uint8_t> out(blobs.size() * kBlob);
    for (size_t i = 0; i < blobs.size(); ++i) {
        const auto& [name, data] = blobs[i];
        const uint64_t name_at = base + out.size();
        out.insert(out.end(), name.begin(), name.end());
        out.push_back(0);
        const uint64_t data_at = base + out.size();
        out.insert(out.end(), data.begin(), data.end());
        const uint32_t len = uint32_t(data.size());
        uint8_t* entry = out.data() + i * kBlob;
        std::memcpy(entry, &name_at, 8);
        std::memcpy(entry + 8, &len, 4);
        std::memcpy(entry + 16, &data_at, 8);
    }
    return out;
}

// The names a title passes (`count` strings, or all blobs if null).
std::optional<std::vector<std::string>> names(const char* const* list, uint32_t count) {
    if (!list) return std::nullopt;
    std::vector<std::string> out;
    for (uint32_t i = 0; i < count; ++i) out.push_back(text(list[i]).value_or(""));
    return out;
}

struct ContainerInfo {
    const char* name;
    const char* display_name;
    uint32_t blob_count;
    uint64_t total_size;
    int64_t last_modified;
    bool needs_sync;
};
static_assert(sizeof(ContainerInfo) == 48);  // XGameSaveContainerInfo

struct BlobInfo {
    const char* name;
    uint32_t size;
};

using ContainerCallback = bool(WINAPI*)(const ContainerInfo*, void*);
using BlobCallback = bool(WINAPI*)(const BlobInfo*, void*);

std::string no_nuls(std::string s) {
    std::erase(s, '\0');
    return s;
}

int64_t unix_seconds(const FILETIME& t) {
    const uint64_t ticks = uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime;
    constexpr uint64_t kEpoch = 116444736000000000ull;  // 1970 in 100 ns since 1601
    return ticks < kEpoch ? 0 : int64_t((ticks - kEpoch) / 10000000ull);
}

// Calls `callback` with the information of each container that passes
// `keep` until it returns false; never under our lock (it may call us).
template <class Keep>
void report(const fs::path& root, Keep keep, void* context, ContainerCallback callback) {
    struct Info {
        std::string name, display;
        uint32_t count;
        uint64_t size;
        int64_t modified;
    };
    std::vector<Info> infos;
    {
        const Saves saves;
        for (const auto& [name, dir] : containers(root)) {
            if (!keep(name)) continue;
            std::optional<Version> v;
            try {
                v = current_named(dir, name);
            } catch (const IoError&) {
            }
            if (!v) continue;
            const auto m = meta(v->dir / kManifest);
            uint64_t size = 0;
            for (const auto& [n, s] : v->sizes()) size += s;
            infos.push_back({no_nuls(v->name), no_nuls(v->display), uint32_t(v->blobs.size()), size,
                             m ? unix_seconds(m->written) : 0});
        }
    }
    for (const Info& i : infos) {
        const ContainerInfo info{i.name.c_str(), i.display.c_str(), i.count, i.size, i.modified, false};
        if (!callback(&info, context)) break;
    }
}

// Where saves live: beside persistent local storage; none before the title
// is set.
std::optional<fs::path> saves_dir(const wchar_t* name) {
    fs::path p(title().storage);
    if (p.has_filename()) p.replace_filename(name);
    else p /= name;
    if (!p.has_parent_path() || p.parent_path().empty()) return std::nullopt;
    return p;
}

// Second cave for play that counts for nothing (VICIOUS_SANDBOX=1): story cave next door only looked into, never touched.
bool sandbox() { return env_trimmed("VICIOUS_SANDBOX") == "1"; }

// New cave gets hunter's own settings from story cave, once. Carried under other name till whole, then named. True: carried now.
constexpr std::string_view kOwnSettings = "SettingsProfileSettings";
bool settings_carried(const fs::path& story, const fs::path& cave) {
    const fs::path from = container_dir(story, kOwnSettings), to = container_dir(cave, kOwnSettings);
    const fs::path half = cave.parent_path() / L"settings.part";
    const Saves saves;
    std::error_code ec;
    if (fs::exists(to, ec) || ec || !fs::is_directory(from, ec)) return false;
    fs::remove_all(half, ec);
    fs::copy(from, half, fs::copy_options::recursive, ec);
    // (Nosy bird sits on fresh kill. Wait till it flies, then carry.)
    if (!ec && !patiently(to, [&] { return MoveFileExW(half.c_str(), to.c_str(), 0) != 0; }))
        ec = std::error_code(int(GetLastError()), std::system_category());
    if (!ec) return true;
    std::error_code left;
    fs::remove_all(half, left);
    log(Level::Warn, kTarget, "saves: the settings could not be taken into the sandbox: " + ec.message());
    return false;
}

const uint8_t kInit = 0;
const uint8_t kQuotaCall = 0;
const uint8_t kDelete = 0;
const uint8_t kRead = 0;
const uint8_t kSubmit = 0;

HRESULT WINAPI initialize_async(const Object*, const void*, const char* config, bool, void* block) {
    const bool apart = sandbox();
    const auto saves = saves_dir(apart ? L"sandbox" : L"saves");
    if (!saves) return xasync::finished(block, &kInit, kNoAccess);
    HRESULT error = kOk;
    auto provider = open_provider(*saves, text(config), error);
    if (!provider) return xasync::finished(block, &kInit, error);
    if (apart) {
        const fs::path story = *saves_dir(L"saves") / provider->root.parent_path().filename() / provider->root.filename();
        const bool carried = settings_carried(story, provider->root);
        log(Level::Info, kTarget, std::string("saves (VICIOUS_SANDBOX): a sandbox with saves of its own; the story's are neither read nor written") +
                                      (carried ? "; your settings were copied into it" : ""));
    }
    Provider* handle = new Provider(std::move(*provider));
    return xasync::finished(block, &kInit, kOk, &handle, sizeof handle);
}
HRESULT WINAPI initialize_result(const Object*, void* block, Provider** out) { return xasync::result(block, &kInit, out); }
void WINAPI close_provider(const Object*, Provider* provider) { delete provider; }

HRESULT WINAPI quota_async(const Object*, const Provider* provider, void* block) {
    if (!provider) return xasync::finished(block, &kQuotaCall, kInvalidArg);
    const int64_t left = int64_t(provider_remaining(*provider));
    return xasync::finished(block, &kQuotaCall, kOk, &left, sizeof left);
}
HRESULT WINAPI quota_result(const Object*, void* block, int64_t* out) { return xasync::result(block, &kQuotaCall, out); }

HRESULT WINAPI delete_async(const Object*, const Provider* provider, const char* name, void* block) {
    const auto n = text(name);
    HRESULT hr = kInvalidArg;
    if (provider && n) hr = valid_container(*n) ? delete_container(provider->root, *n) : kInvalidContainerName;
    return xasync::finished(block, &kDelete, hr);
}
HRESULT WINAPI delete_result(const Object*, void* block) { return xasync::get_result(block, &kDelete, 0, nullptr, nullptr); }

// Reports the container if it exists; a missing one is no error, the
// callback just does not run.
HRESULT WINAPI container_info(const Object*, const Provider* provider, const char* name, void* context, ContainerCallback callback) {
    const auto n = text(name);
    if (!provider || !n || !callback) return kInvalidArg;
    if (!valid_container(*n)) return kInvalidContainerName;
    report(provider->root, [&](const std::string& c) { return c == *n; }, context, callback);
    return kOk;
}

HRESULT WINAPI enumerate_containers(const Object*, const Provider* provider, void* context, ContainerCallback callback) {
    if (!provider || !callback) return kInvalidArg;
    report(provider->root, [](const std::string&) { return true; }, context, callback);
    return kOk;
}

// The container exists once an update to it is submitted.
HRESULT WINAPI create_container(const Object*, const Provider* provider, const char* name, Container** out) {
    const auto n = text(name);
    if (!provider || !n) return kInvalidArg;
    if (!valid_container(*n)) return kInvalidContainerName;
    if (!out) return kInvalidArg;
    *out = new Container{*n, container_dir(provider->root, *n)};
    return kOk;
}
void WINAPI close_container(const Object*, Container* container) { delete container; }

HRESULT WINAPI enumerate_blobs(const Object*, const Container* c, const char* prefix, void* context, BlobCallback callback) {
    if (!c || !callback) return kInvalidArg;
    const std::string p = text(prefix).value_or("");
    std::vector<std::pair<std::string, uint64_t>> blobs;
    {
        const Saves saves;
        try {
            if (const auto v = current_named(c->dir, c->name)) blobs = v->sizes();
        } catch (const IoError&) {
        }
    }
    for (const auto& [name, size] : blobs) {
        if (name.compare(0, p.size(), p) != 0 || name.size() < p.size()) continue;
        const std::string n = no_nuls(name);
        const BlobInfo info{n.c_str(), uint32_t(size)};
        if (!callback(&info, context)) break;
    }
    return kOk;
}

std::atomic<uint64_t> reads{0};

HRESULT WINAPI read_blobs(const Object*, const Container* c, const char* const* blob_names, uint32_t* count, size_t size, uint8_t* out) {
    if (!c) return kInvalidArg;
    reads.fetch_add(1, std::memory_order_relaxed);
    const uint32_t wanted = count ? *count : 0;
    Read blobs;
    if (const HRESULT hr = read(*c, names(blob_names, wanted), blobs); hr != kOk) return hr;
    const auto bytes = layout(blobs, reinterpret_cast<uintptr_t>(out));
    if (!out || size < bytes.size()) return kBufferTooSmall;
    std::memcpy(out, bytes.data(), bytes.size());
    return put(count, uint32_t(blobs.size()));
}

// Read at once; the result holds the layout with pointers relative to the
// title's buffer, fixed up when the title takes it.
HRESULT WINAPI read_async(const Object*, const Container* c, const char* const* blob_names, uint32_t count, void* block) {
    if (!c) return xasync::finished(block, &kRead, kInvalidArg);
    reads.fetch_add(1, std::memory_order_relaxed);
    Read blobs;
    if (const HRESULT hr = read(*c, names(blob_names, count), blobs); hr != kOk) return xasync::finished(block, &kRead, hr);
    const auto bytes = layout(blobs, 0);
    return xasync::finished(block, &kRead, kOk, bytes.data(), bytes.size());
}
HRESULT WINAPI read_result(const Object*, void* block, size_t size, uint8_t* out, uint32_t* count) {
    size_t used = 0;
    const HRESULT hr = xasync::get_result(block, &kRead, size, out, &used);
    // The documented error for a small buffer; the result stays for a retry
    // with a larger one.
    if (hr == kNotSufficientBuffer) return kBufferTooSmall;
    if (hr < 0) return hr;
    // The first name follows the blob array, so its offset gives the count.
    size_t blobs = 0;
    if (used != 0) {
        uint64_t first = 0;
        std::memcpy(&first, out, 8);
        blobs = size_t(first / kBlob);
    }
    for (size_t i = 0; i < blobs; ++i) {
        for (const size_t field : {size_t(0), size_t(16)}) {
            uint64_t p = 0;
            std::memcpy(&p, out + i * kBlob + field, 8);
            p += reinterpret_cast<uintptr_t>(out);
            std::memcpy(out + i * kBlob + field, &p, 8);
        }
    }
    return put(count, uint32_t(blobs));
}

HRESULT WINAPI create_update(const Object*, const Container* c, const char* display, Update** out) {
    if (!c) return kInvalidArg;
    if (!out) return kInvalidArg;
    *out = new Update{c->name, c->dir, text(display), {}};
    return kOk;
}
void WINAPI close_update(const Object*, Update* update) { delete update; }

HRESULT WINAPI write_blob(const Object*, Update* update, const char* name, const uint8_t* data, size_t size) {
    const auto n = text(name);
    if (!update || !n) return kInvalidArg;
    if (n->empty() || (!data && size > 0)) return kInvalidArg;
    if (size > kMaxUpdate) return kUpdateTooBig;
    update->changes.emplace_back(*n, size == 0 ? std::make_shared<const std::vector<uint8_t>>()
                                               : std::make_shared<const std::vector<uint8_t>>(data, data + size));
    return kOk;
}

HRESULT WINAPI delete_blob(const Object*, Update* update, const char* name) {
    const auto n = text(name);
    if (!update || !n || n->empty()) return kInvalidArg;
    update->changes.emplace_back(*n, nullptr);
    return kOk;
}

// `submit`, and a line of what it took.
HRESULT written(const Update& u, std::chrono::steady_clock::time_point handed) {
    using Ms = std::chrono::duration<double, std::milli>;
    const auto from = std::chrono::steady_clock::now();
    HRESULT hr = kNoAccess;
    try {
        hr = submit(u);
    } catch (const IoError& e) {
        hr = io_error(u.dir, e);
    } catch (const std::exception& e) {
        hr = io_error(u.dir, IoError::other(e.what()));
    }
    const auto to = std::chrono::steady_clock::now();
    size_t bytes = 0;
    for (const auto& [name, data] : u.changes)
        if (data) bytes += data->size();
    log(hr == kOk ? Level::Info : Level::Warn, kTarget,
        std::string(hr == kOk ? "saves: a save is on disk" : "saves: a save was not written") + " container=" + as_quoted(u.name) +
            " blobs=" + std::to_string(u.changes.size()) + " bytes=" + std::to_string(bytes) + " ms=" +
            fixed(Ms(to - from).count(), 1) + " waited_ms=" + fixed(Ms(from - handed).count(), 1) +
            (hr == kOk ? "" : " error=" + hex(uint32_t(hr))));
    return hr;
}

// The update is the title's to close as soon as this returns: a copy of it
// goes to the save thread.
HRESULT WINAPI submit_async(const Object*, const Update* update, void* block) {
    if (!update) return xasync::finished(block, &kSubmit, kInvalidArg);
    const auto handed = std::chrono::steady_clock::now();
    return xasync::pending_on(
        block, &kSubmit, [u = *update, handed] { return xasync::Outcome{written(u, handed), {}}; },
        [](void* context, void(__stdcall* run)(void*, bool)) { writer().hand(context, run); });
}
HRESULT WINAPI submit_result(const Object*, void* block) { return xasync::get_result(block, &kSubmit, 0, nullptr, nullptr); }

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

const void* const kMethods[] = {
    m(&missing_at<0>),
    m(&add_ref),
    m(&add_ref),
    m(&missing_at<3>),          // 0x18 initialize (blocking)
    m(&initialize_async),       // 0x20
    m(&initialize_result),      // 0x28
    m(&close_provider),         // 0x30
    m(&missing_at<7>),          // 0x38 remaining quota (blocking)
    m(&quota_async),            // 0x40
    m(&quota_result),           // 0x48
    m(&missing_at<10>),         // 0x50 delete (blocking)
    m(&delete_async),           // 0x58
    m(&delete_result),          // 0x60
    m(&container_info),         // 0x68
    m(&enumerate_containers),   // 0x70
    m(&missing_at<15>),         // 0x78 by name prefix
    m(&create_container),       // 0x80
    m(&close_container),        // 0x88
    m(&missing_at<18>),         // 0x90 all blob info
    m(&enumerate_blobs),        // 0x98 by name prefix
    m(&read_blobs),             // 0xa0
    m(&read_async),             // 0xa8
    m(&read_result),            // 0xb0
    m(&create_update),          // 0xb8
    m(&close_update),           // 0xc0
    m(&write_blob),             // 0xc8
    m(&delete_blob),            // 0xd0
    m(&missing_at<27>),         // 0xd8 submit (blocking)
    m(&submit_async),           // 0xe0
    m(&submit_result),          // 0xe8
};
static_assert(sizeof kMethods / sizeof *kMethods == 30);
const Object kObject{kMethods, "game save"};

}  // namespace

uint64_t saves_read() { return reads.load(std::memory_order_relaxed); }

bool saves_written(uint32_t ms) {
    if (writer().settled(ms)) return true;
    log(Level::Warn, kTarget, "saves: the game ends with a save not on disk after " + std::to_string(ms) + " ms");
    return false;
}

std::vector<vicious_hle_interface> xgamesave_interfaces() {
    return {{kProvider, kProvider, &kObject}, {kProvider, kIid2026, &kObject}};
}

// The save helpers, for the differential test (tests\hle).
namespace save_test {
std::string file_name_of(std::string_view name) { return file_name(name); }
std::optional<std::string> decoded(const std::string& file) { return decode(file); }
std::string dir_of(std::string_view name) { return utf8(container_dir(fs::path(L"r"), name).wstring()); }
bool valid(std::string_view name) { return valid_container(name); }
std::vector<uint8_t> manifest_of(const std::string& name, const std::string& display, const std::vector<std::string>& blobs) {
    return manifest(name, display, blobs);
}
std::optional<std::vector<std::string>> parsed(const std::vector<uint8_t>& bytes) { return parse_manifest(bytes); }
std::optional<uint64_t> version_of(std::string_view name) { return version_number(name); }
std::optional<int32_t> room(uint64_t written, uint64_t replaced, uint64_t used, uint64_t free) {
    return no_room(written, replaced, used, free);
}
// Commits versions into `dir` and reads the current one back, as the
// fixture's text has it.
struct Commit {
    uint64_t number;
    std::string name, display;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> blobs;
};
std::string round(const fs::path& dir, const std::vector<Commit>& commits) {
    for (const Commit& c : commits) {
        Blobs b;
        for (const auto& [k, v] : c.blobs) b.push_back({k, Source{&v, {}}});
        try {
            commit(dir, c.number, c.name, c.display, b);
        } catch (const IoError&) {
            return "commit-error";
        }
    }
    try {
        const auto v = current(dir);
        if (!v) return "none";
        std::string s = "v" + std::to_string(v->number) + " " + v->name + " " + v->display + " " +
                        std::to_string(v->blobs.size());
        for (size_t i = 0; i < v->blobs.size(); ++i) {
            std::string hexed;
            try {
                for (const uint8_t x : read_file(v->dir / std::to_wstring(i))) {
                    char h[4];
                    std::snprintf(h, sizeof h, "%02x", x);
                    hexed += h;
                }
            } catch (const IoError&) {
            }
            s += " " + v->blobs[i] + "=" + hexed;
        }
        return s;
    } catch (const IoError&) {
        return "current-error";
    }
}
bool settings_carried_of(const fs::path& story, const fs::path& cave) { return settings_carried(story, cave); }
// `count` updates of one container through the title's calls, each closed as
// soon as it is handed in: every one writes the blob "a" and one of its own.
// What is read back at once, how many blobs there are, and how many of the
// calls came to a good end.
std::string handed_in(const fs::path& root, uint32_t count) {
    const Container c{"slot", container_dir(root, "slot")};
    std::vector<xasync::AsyncBlock> blocks(count);
    for (uint32_t i = 0; i < count; ++i) {
        Update* u = nullptr;
        if (create_update(nullptr, &c, "Slot", &u) != kOk) return "no update";
        const std::string value = std::to_string(i);
        const auto* bytes = reinterpret_cast<const uint8_t*>(value.data());
        write_blob(nullptr, u, "a", bytes, value.size());
        write_blob(nullptr, u, ("own" + value).c_str(), bytes, value.size());
        submit_async(nullptr, u, &blocks[i]);
        close_update(nullptr, u);
    }
    Read a;
    if (read(c, std::vector<std::string>{"a"}, a) != kOk) return "no blob";
    std::string out = "a=" + std::string(a[0].second.begin(), a[0].second.end());
    uint32_t blobs = 0;
    enumerate_blobs(nullptr, &c, nullptr, &blobs, [](const BlobInfo*, void* n) {
        ++*static_cast<uint32_t*>(n);
        return true;
    });
    uint32_t good = 0;
    for (auto& b : blocks) good += xasync::get_status(&b, true) == kOk ? 1 : 0;
    return out + " blobs=" + std::to_string(blobs) + " good=" + std::to_string(good);
}
}  // namespace save_test

}  // namespace vicious::hle
