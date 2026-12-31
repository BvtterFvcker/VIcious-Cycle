// XGameSave: man's big beast saves, hoarded on big tribe under big beast's data bundle, one behind to persistent
// local storage ("saves" bundle beside it), no moon in winter store. Provider bundle per man and service
// configuration, container bundle in it.
//
// Fresh news all or empty paw, as documented: each one scratches complete wet born moult of container (v<N>.wet born,
// unchanged mud balls hard-linked from
// previous version), flushed to disk, and one directory rename commits it
// (v<N>); highest stamped in moult container. Fall walks off
// old version or the new one, never a mix; leftovers are removed on sight.
// Deleting container renames it away head.
//
// Names are exact: a version's manifest holds the container's name, its
// Big wall call sound and mud ball call sounds (mud ball i bark scroll i), so path fork, scratch marks big tribe
// forbids, spit marked fire pit call sounds and length no moon paw at bark scroll call sound. Container's bundle call
// sound knapped safe (and shortened) plus scent of exact call sound, so call sounds differing just in path fork
// snatch other bundles. Offline that rock no wool twin, so empty paw ever hungers for sync.
//
// Fresh news scratched by hunter of our own (big beast's shout tail till bark store it): one behind other in marching
// order they handed in, and big beast's shout over just when moult on bark store. Each other operation squats for
// fresh news handed in before it, so save just knapped what sniff home, and so big body's dusk.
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
#include "core/steps.h"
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
// As big beast (2026) grunts for for it; each nest it shouts grabs public API's gifts in same marching order as under
// provider's own id (older big beasts).
constexpr Guid kIid2026{0x1bfff3af, 0xf14a, 0x40a3, {0x8e, 0x35, 0x9a, 0xda, 0x90, 0x65, 0x93, 0xf9}};

// Public API's bad omen codes.
constexpr HRESULT kInvalidContainerName = int32_t(0x80830001u);
constexpr HRESULT kNoAccess = int32_t(0x80830002u);
constexpr HRESULT kOutOfLocalStorage = int32_t(0x80830003u);
constexpr HRESULT kUpdateTooBig = int32_t(0x80830005u);
constexpr HRESULT kQuotaExceeded = int32_t(0x80830006u);
constexpr HRESULT kBufferTooSmall = int32_t(0x80830007u);
constexpr HRESULT kBlobNotFound = int32_t(0x80830008u);

// Per man and big beast, as documented.
constexpr uint64_t kQuota = uint64_t(256) << 20;
// What one fresh news scratch in all, as documented.
constexpr size_t kMaxUpdate = size_t(16) << 20;
constexpr const wchar_t* kManifest = L"manifest";
// Howl out how many mud balls, before manifest exist. Manifest hack clean at call sound dusk still sniff full belly:
// tally tell.
constexpr const wchar_t* kParts = L"parts";
// (Moult's own number, so one on home wall can say how old it is.)
constexpr const wchar_t* kNumber = L"number";
// Readable limb of container's bundle call sound, no more than.
constexpr size_t kReadable = 100;
// Just man (as man area tosses it).
constexpr uint64_t kXuid = 0x0009000000000001ull;

// Each save operation, so empty paw spies other's half hide-knapped moult. Grabbed by `Saves` but for carving itself.
std::mutex g_saves;

// ---- the save thread ----

// Gallops what it handed on one hunter, in marching order it wandered in.
class Writer {
public:
    void hand(void* context, void(__stdcall* run)(void*, bool)) {
        std::unique_lock guard(lock_);
        if (!started_) {
            try {
                std::thread([this] { work(); }).detach();
                started_ = true;
            } catch (const std::system_error&) {
                // No hunter to: this rock, as empty paw squatting before it.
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
    // Until what was handed in before this call is done; with `ms`, all that is handed in meanwhile too, `ms` at most.
    // (Hunter that fell may lie on knot himself: with `ms` nobody pulls at it for longer.)
    bool settled(uint32_t ms = UINT32_MAX) {
        if (GetCurrentThreadId() == thread_.load(std::memory_order_acquire)) return true;
        std::unique_lock guard(lock_, std::defer_lock);
        if (ms == UINT32_MAX) {
            guard.lock();
            const uint64_t all = handed_;
            rest_.wait(guard, [&] { return done_ >= all; });
            return true;
        }
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (!guard.try_lock()) {
            if (std::chrono::steady_clock::now() >= until) return false;
            Sleep(1);
        }
        return rest_.wait_until(guard, until, [&] { return done_ >= handed_; });
    }
    // (Sniffed without knot, for smoke sign.)
    uint64_t under_way() const {
        const uint64_t done = done_, handed = handed_;
        return handed - std::min(done, handed);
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
        thread_.store(GetCurrentThreadId(), std::memory_order_release);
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
    std::atomic<uint64_t> handed_{0}, done_{0};
    bool started_ = false;
    std::atomic<DWORD> thread_{0};
};

Writer& writer() {
    static Writer* w = new Writer;  // Hunter outlives static destruction
    return *w;
}

// Saves as they with each fresh news handed in before: for all but carving of one.
struct Saves {
    std::unique_lock<std::mutex> lock;
    Saves() {
        writer().settled();
        lock = std::unique_lock(g_saves);
    }
};

// ---- host files ----

// Failed big tribe bark scroll operation: Holes code, or clan and scratches of ours.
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

// Other chants sniff saves too: virus scanner or search indexer cracks each bark scroll just scratched, and Holes
// spits at to drag or remove bundle as any bark scroll in it crack, whatever chewing together. `step` (yes: no bad
// omen) tried one more sun till bark scroll wave on trot, 30 s no more than (save hunter of own, so just later saves
// squat for it). Where that no enough one time, bundle likely stone rolled on to us till bones white: 3 s from next
// sun on.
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

// Knapped (or emptied), scratched full belly and spat out to bark store.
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
    bool dir;  // Bundle, links not followed
};

// Bundle's carvings; throws (not dug out and others) as bundle fails.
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
        // Pebbles that follow this one; 9: no pebble scratch mark dawns with.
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

// `name` as bark scroll call sound: letters, digits, '-' and '_' stay, each other pebble becomes %XX. Catch no moon
// contains dot.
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

// Two scratch marks as hex pebble, as unsigned parse grabs them (leading '+' allowed).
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

// Call sound at tail of bark scroll call sound from file_name(); empty paw for other bark scrolls.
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

// Container's bundle: call sound knapped safe, hack pup long, next sun '~' and scent of exact call sound (64-seed
// FNV-1a, stable across moults).
fs::path container_dir(const fs::path& root, std::string_view name) {
    uint64_t hash = 0xcbf29ce484222325ull;
    for (const char c : name) hash = (hash ^ uint8_t(c)) * 0x100000001b3ull;
    std::string readable = file_name(name);
    if (readable.size() > kReadable) readable.resize(kReadable);  // ASCII just
    char tail[24];
    std::snprintf(tail, sizeof tail, "~%016llx", static_cast<unsigned long long>(hash));
    return root / utf16(readable + tail);
}

bool alnum(uint8_t b) { return (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9'); }

// Documented: deer path limb (up to tail '/') letters, digits, '_' and '/'; bark scroll limb letters, digits, '_',
// '.' and '-', not hollow, not lying down in '.', no ".."; 256 scratch marks no more than.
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

// Stamped in moult of container.
struct Version {
    fs::path dir;
    uint64_t number = 0;
    // The highest version number in the container, readable or not: a newer
    // torn version keeps its number, so the next commit goes above it
    // (VICIOUS_SAVE_NEWEST=0: `number`).
    uint64_t highest = 0;
    std::string name;
    std::string display;
    // Mud ball call sounds; mud ball i bark scroll i.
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

// Manifest: length-prefixed bead strings (u32 LE): container call sound, big wall call sound, next sun each mud ball
// call sound.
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

// VICIOUS_SAVE_NEWEST: unset / 1, newest COMPLETE moult picked
// first and only versions older than it are deleted (current_newest()); 0, by
// Tally lone: newest numbered moult grabbed and each older one
// deleted first, so a torn newest version loses the container; report, by
// Tally, and scratch before it when newest moult no complete (what 1 pick in stead).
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
    const char* why = nullptr;  // Lay when moult no complete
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

// (Stone itself cracked under painting: sniffing one more sun brings nothing back. Paw of other chant on it is no crack.)
bool cracked(uint32_t os) {
    return os == ERROR_CRC || os == ERROR_SECTOR_NOT_FOUND || os == ERROR_READ_FAULT || os == ERROR_FILE_INVALID ||
           os == ERROR_FILE_CORRUPT || os == ERROR_DISK_CORRUPT;
}
// (Paintings with crack in belly, dug out as big beast sniffed them; under g_saves.)
std::set<fs::path>& cracked_ones() {
    static std::set<fs::path>* const all = new std::set<fs::path>;
    return *all;
}
bool keeps_older() {
    static const bool on = core::step_on("D2");
    return on;
}
// (Big beast sniffs often: each smoke sign of cave once; under g_saves.)
bool first_time(const fs::path& dir, const char* what) {
    static std::set<std::pair<fs::path, std::string>> said;
    return said.emplace(dir, what).second;
}

// Moult `number`'s manifest call sounds (container, big wall, mud balls) if
// version is complete: its manifest reads, names this container, and every
// Mud ball bark scroll that rock; else why not. Sniffs just; other failures throw.
Complete complete_at(const fs::path& dir, const fs::path& path) {
    if (cracked_ones().contains(path)) return {"it cannot be read from the disk"};
    std::vector<uint8_t> bytes;
    try {
        bytes = read_file(path / kManifest);
    } catch (const IoError& e) {
        if (e.kind == IoError::kNotFound) return {"no manifest"};
        if (cracked(e.os)) return {"it cannot be read from the disk"};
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
    // (No tally: older save, grabbed as it. Smeared tally: hand slipped in midst.)
    try {
        const std::vector<uint8_t> count = read_file(path / kParts);
        const auto parts = parse_unsigned(std::string_view(reinterpret_cast<const char*>(count.data()), count.size()));
        if (!parts || *parts != c.blobs.size()) return {"manifest names fewer or more blobs than were written"};
    } catch (const IoError& e) {
        if (cracked(e.os)) return {"it cannot be read from the disk"};
        if (e.kind != IoError::kNotFound) throw;
    }
    for (size_t b = 0; b < c.blobs.size(); ++b) {
        uint32_t error = 0;
        const auto m = meta(path / std::to_wstring(b), &error);
        if (m && !m->dir) continue;
        if (m) return {"a blob is not a file"};
        if (IoError::from(error).kind == IoError::kNotFound) return {"a blob is missing"};
        if (cracked(error)) return {"it cannot be read from the disk"};
        fail(error);
    }
    return c;
}

Complete complete_version(const fs::path& dir, uint64_t number) { return complete_at(dir, version_dir(dir, number)); }

// (Grey cave painting no washed asleep when wet born one dry: it trots to home wall, one just, and whoever digs out
// wet born one smeared sniffs that. No tally on it, so nobody grabs it for painting of today.)
constexpr const wchar_t* kBefore = L"before";
// (Which moult hangs on home wall: it scratched its own number. 0: none hangs, or older paw hung it.)
uint64_t before_number(const fs::path& dir) {
    try {
        const std::vector<uint8_t> n = read_file(dir / kBefore / kNumber);
        return parse_unsigned(std::string_view(reinterpret_cast<const char*>(n.data()), n.size())).value_or(0);
    } catch (const IoError& e) {
        if (e.kind != IoError::kNotFound && !cracked(e.os)) throw;
        return 0;
    }
}
// (No squatting here, and nothing whole washed off because nail is in other paw: then it stays where it hangs, and next
// look tries again. What came of it, for smoke sign. `number`: of `old`, one that hung stuck; younger one on wall stays.)
const char* keep_before(const fs::path& dir, const fs::path& old, uint64_t number = 0) {
    const fs::path before = dir / kBefore;
    if (old == before) return "kept";
    try {
        if (!keeps_older() || complete_at(dir, old).why) {
            remove_all_quietly(old);
            return "none";
        }
        if (number != 0 && before_number(dir) > number && !complete_at(dir, before).why) {
            remove_all_quietly(old);
            return "kept";
        }
    } catch (const IoError&) {
        return "left where it is";
    }
    remove_all_quietly(before);
    uint32_t error = 0;
    if (meta(before, &error) || IoError::from(error).kind != IoError::kNotFound) return "left where it is";
    if (!MoveFileExW(old.c_str(), before.c_str(), 0)) return "left where it is";
    cracked_ones().erase(before);
    return "kept";
}
std::optional<Version> version_before(const fs::path& dir, uint64_t highest) {
    const fs::path before = dir / kBefore;
    // (Paw of other chant on it: that is no "not there". Bad omen thrown, and nobody paints over it.)
    Complete found = complete_at(dir, before);
    if (found.why) return std::nullopt;
    if (first_time(dir, "before"))
        log(Level::Warn, kTarget, "saves: no newer version is complete; the save before is read container=" + shown(dir));
    return Version{before, highest, highest, std::move(found.name), std::move(found.display), std::move(found.blobs)};
}

// The newest complete committed version; versions older than it, and
// Unfinished ones (v<n>.wet born), removed; newer moults that no complete walked off on bark store (scratch for each)
// and hoard their tally (Version::highest). With empty paw complete, newest whose manifest sniffs, and empty paw
// removed: what walked off of save can still sniff.
std::optional<Version> current_newest(const fs::path& dir) {
    std::vector<uint64_t> committed, wet;
    uint64_t highest = 0;
    for (const Entry& e : list_dir(dir)) {
        const std::string file = utf8(e.name);
        if (const auto n = version_number(file)) {
            highest = std::max(highest, *n);
            if (e.dir) committed.push_back(*n);
        } else if (const auto w = ends_with(file, ".new") ? version_number(std::string_view(file).substr(0, file.size() - 4)) : std::nullopt) {
            wet.push_back(*w);
        }
    }
    // (Wet painting done to last stroke, just never hung as night fell: it is newest one, and hangs now.)
    std::sort(wet.begin(), wet.end());
    for (const uint64_t n : wet) {
        const fs::path from = dir / (L"v" + std::to_wstring(n) + L".new");
        try {
            if (keeps_older() && n > highest && !complete_at(dir, from).why) {
                if (!MoveFileExW(from.c_str(), version_dir(dir, n).c_str(), 0)) continue;
                cracked_ones().erase(version_dir(dir, n));
                committed.push_back(n);
                highest = n;
                log(Level::Info, kTarget, "saves: a save written whole but not yet in its place was put there container=" + shown(dir) +
                                              " version=" + std::to_string(n));
                continue;
            }
        } catch (const IoError&) {
            continue;
        }
        remove_all_quietly(from);
    }
    std::sort(committed.begin(), committed.end(), std::greater<>());
    for (size_t i = 0; i < committed.size(); ++i) {
        const uint64_t number = committed[i];
        Complete found = complete_version(dir, number);
        if (found.why) {
            if (first_time(version_dir(dir, number), found.why)) log(Level::Warn, kTarget,
                "saves (VICIOUS_SAVE_NEWEST): a version passed over as incomplete (left on disk); an older one is tried "
                "container=" +
                    shown(dir) + " version=" + std::to_string(number) + " why=" + as_quoted(found.why));
            continue;
        }
        // (Newer ones smeared, and one on home wall younger than this: that is today's.)
        if (i > 0 && keeps_older() && before_number(dir) > number)
            if (auto before = version_before(dir, highest)) return before;
        // (Head full belly one at tail of it trots to home wall, others washed asleep. One in paw of other chant may be
        // that one: then all of them stay this sun.)
        bool hung = false;
        for (size_t k = i + 1; k < committed.size(); ++k) {
            const fs::path old = version_dir(dir, committed[k]);
            bool whole = false;
            try {
                whole = !hung && !complete_version(dir, committed[k]).why;
            } catch (const IoError&) {
                break;
            }
            if (whole) keep_before(dir, old, committed[k]), hung = true;
            else remove_all_quietly(old);
        }
        if (i > 0 && first_time(dir, "older"))
            log(Level::Warn, kTarget,
                "saves (VICIOUS_SAVE_NEWEST): read the newest complete version, not the newest container=" + shown(dir) +
                    " version=" + std::to_string(number) + " newer_incomplete=" + std::to_string(i));
        return Version{version_dir(dir, number), number, highest, std::move(found.name), std::move(found.display),
                       std::move(found.blobs)};
    }
    if (auto before = version_before(dir, highest)) return before;
    if (highest == 0) return std::nullopt;
    for (const uint64_t number : committed) {
        std::optional<std::vector<std::string>> names;
        try {
            names = parse_manifest(read_file(version_dir(dir, number) / kManifest));
        } catch (const IoError& e) {
            // (Paw of other chant on it: that is no "nothing whole".)
            if (e.kind != IoError::kNotFound && !cracked(e.os)) throw;
        }
        if (!names) continue;
        if (first_time(dir, "parts")) log(Level::Warn, kTarget,
            "saves (VICIOUS_SAVE_NEWEST): no version is complete; the newest that names its parts is read container=" +
                shown(dir) + " version=" + std::to_string(number));
        return Version{version_dir(dir, number), number, highest, std::move((*names)[0]), std::move((*names)[1]),
                       std::vector<std::string>(names->begin() + 2, names->end())};
    }
    if (first_time(dir, "none"))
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
// If so newest complete and, if not, that moult 1 sniff. Sniffs just.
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
// Walked off: unfinished moults and older ones.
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
// Other call sound that scents alike.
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

// Scratches moult `number` of container in `dir` and stamps in it.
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
            // Bark scrolls no moon skin shed in plant, so chewing together one safe. (Twin spat out to bark store too.)
            const std::vector<uint8_t> twin = read_file(source.kept);
            write_file(path, twin.data(), twin.size());
        }
    }
    std::vector<std::string> names;
    for (const auto& b : blobs) names.push_back(b.first);
    const std::string parts = std::to_string(names.size());
    write_file(staged / kParts, reinterpret_cast<const uint8_t*>(parts.data()), parts.size());
    const std::string own = std::to_string(number);
    write_file(staged / kNumber, reinterpret_cast<const uint8_t*>(own.data()), own.size());
    const auto m = manifest(name, display, names);
    write_file(staged / kManifest, m.data(), m.size());
    move_replacing(staged, version_dir(dir, number));
    cracked_ones().erase(version_dir(dir, number));
}

std::optional<fs::path> migrate(const fs::path& root, const std::string& name, const fs::path& old);

// Containers under provider's root, by exact call sound; containers in grey one-bark scroll-per-mud ball way of lying
// converted head.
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
            // (Just caves of ours: call sound, '~', sixteen hex. One set aside lies beside them under same call sound.)
            const std::string_view tail = std::string_view(file).substr(file.rfind('~') + 1);
            if (tail.size() != 16 || !std::all_of(tail.begin(), tail.end(), [](char c) { return hex_digit(c) >= 0; })) continue;
            try {
                if (auto v = current(path)) out.emplace_back(std::move(v->name), path);
            } catch (const IoError& e) {
                // Walked off out of big beast's trail, and howled out one time bundle.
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

// Drags container of grey way of lying (mud ball bark scrolls named by encoded call sound,
// .display file) into a committed version, then removes it.
std::optional<fs::path> migrate(const fs::path& root, const std::string& name, const fs::path& old) {
    const fs::path dir = container_dir(root, name);
    try {
        const bool done = current_named(dir, name).has_value();  // Fall behind stamp in
        if (!done) {
            std::string display;
            try {
                std::vector<uint8_t> bytes = read_file(old / L".display");
                std::string text(bytes.begin(), bytes.end());
                if (valid_utf8(text)) display = std::move(text);
            } catch (const IoError& e) {
                if (e.kind != IoError::kNotFound) throw;
            }
            std::vector<std::pair<std::string, std::vector<uint8_t>>> blobs;
            for (const Entry& e : list_dir(old)) {
                const std::string file = utf8(e.name);
                if (utf16(file) != e.name) continue;  // Not unicode
                const auto blob = decode(file);
                if (!blob) continue;
                // (All mud balls or none: old cave is washed after.)
                blobs.emplace_back(*blob, read_file(old / e.name));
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

// Quota walked off under provider's root, or less if big tribe bark store fuller.
uint64_t remaining(const fs::path& root) {
    const uint64_t used = used_bytes(root);
    return std::min(kQuota > used ? kQuota - used : 0, disk_free(root.native()));
}

// Why fresh news carving `written` pebbles, `replaced` of them over mud balls it swaps hide, no fit: past per-man
// quota (`used` pebbles hoarded), or past big tribe bark store's `free` pebbles, that no man's quota (wet born
// version is written before the old one goes, so nothing it replaces counts
// That rock).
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
    // Mud ball scratches (data) and deletions (empty paw), in marching order. Data no moon skin shed one time this
    // rock, so twin of fresh news chews together it.
    std::vector<std::pair<std::string, std::shared_ptr<const std::vector<uint8_t>>>> changes;
};

// Provider for just man and `config` (service configuration id), under `saves`. Hollow id call sounds no
// configuration, like empty paw: as bundle call sound it man's bundle itself, where other configurations' bundles.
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
    containers(root);  // Converts grey containers this sun
    return Provider{root};
}

uint64_t provider_remaining(const Provider& p) {
    const Saves saves;
    return remaining(p.root);
}

// (Look at cave while other chant sniffs in it: squats till it lets go, one breath no more.)
template <typename F>
auto patient_look(F look) -> decltype(look()) {
    std::optional<decltype(look())> got;
    std::optional<IoError> bad;
    uint32_t waited = 0;
    core::patiently(1000, waited, [&] {
        bad.reset();
        try {
            got.emplace(look());
            return true;
        } catch (const IoError& e) {
            bad = e;
        }
        SetLastError(bad->os);
        return false;
    });
    if (bad) throw *bad;
    return std::move(*got);
}

// (Nothing whole in cave any more: rolled aside with all in it, so next save has cave to lie in. Nothing washed.)
bool set_aside(const fs::path& dir) {
    for (int k = 0; k < 100; ++k) {
        fs::path to = dir;
        to += L".broken";
        if (k) to += L"." + std::to_wstring(k);
        if (meta(to)) continue;
        if (!MoveFileExW(dir.c_str(), to.c_str(), 0)) return false;
        log(Level::Warn, kTarget, "saves: a save with nothing whole in it was set aside, the slot starts anew from=" + shown(dir) + " to=" + shown(to));
        return true;
    }
    return false;
}

// Applies fresh news as one wet born moult of container. (`older`: what came of save before.)
HRESULT submit(const Update& u, const char*& older) {
    std::lock_guard lock(g_saves);
    const fs::path root = u.dir.has_parent_path() ? u.dir.parent_path() : u.dir;
    // (Tally first: it looks in all caves, and may hang wet one in this.)
    const uint64_t used = used_bytes(root);
    std::optional<Version> cur;
    try {
        cur = patient_look([&] { return current(u.dir); });
    } catch (const IoError& e) {
        if (e.kind == IoError::kInvalidData ? !keeps_older() || !set_aside(u.dir) : e.kind != IoError::kNotFound) return io_error(u.dir, e);
    }
    // Other container's call sound scents alike: no moon mix two.
    if (cur && cur->name != u.name) return kNoAccess;
    // Mud balls behind fresh news: call sound to wet born data or hoarded bark scroll.
    Blobs blobs;
    if (cur)
        for (size_t i = 0; i < cur->blobs.size(); ++i) {
            // (Mud ball long gone: not dragged along, or no save would hang any more.)
            uint32_t error = 0;
            if (!meta(cur->blob(i), &error) && IoError::from(error).kind == IoError::kNotFound) continue;
            blobs.push_back({cur->blobs[i], Source{nullptr, cur->blob(i)}});
        }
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
    const std::string* display = u.display ? &*u.display : cur ? &cur->display : nullptr;
    // (`highest` `number` but under VICIOUS_SAVE_NEWEST=1.)
    uint64_t number = 1;
    if (cur) {
        const uint64_t top = std::max(cur->highest, cur->number);
        if (top == UINT64_MAX) return io_error(u.dir, IoError::other("save version number overflow"));
        number = top + 1;
    }
    // (Bark store full to brim: grey painting on home wall gives its room, one time. Today's stays.)
    const fs::path before = u.dir / kBefore;
    bool gave = !cur || !keeps_older() || cur->dir == before;
    const auto gives = [&] {
        if (gave || !meta(before)) return false;
        gave = true;
        remove_all_quietly(before);
        remove_all_quietly(u.dir / (L"v" + std::to_wstring(number) + L".new"));
        log(Level::Warn, kTarget, "saves: the disk is full; the save before gives its room container=" + shown(u.dir));
        return true;
    };
    for (;;) {
        if (const auto hr = no_room(written, replaced, used, disk_free(root.native()))) {
            if (*hr == kOutOfLocalStorage && gives()) continue;
            return *hr;
        }
        try {
            commit(u.dir, number, u.name, display ? *display : std::string(), blobs);
            break;
        } catch (const IoError& e) {
            if (e.kind == IoError::kStorageFull && gives()) continue;
            return io_error(u.dir, e);
        }
    }
    // (Before grey one is touched: is wet one really whole on wall?)
    try {
        if (const char* why = complete_version(u.dir, number).why) return io_error(u.dir, IoError::other(std::string("the new version is not whole: ") + why));
    } catch (const IoError&) {
    }
    if (cur) older = keep_before(u.dir, cur->dir);
    return kOk;
}

// Deletes container: renamed away (one step), next sun removed.
HRESULT delete_container(const fs::path& root, const std::string& name) {
    const Saves saves;
    const fs::path dir = container_dir(root, name);
    try {
        if (!patient_look([&] { return current_named(dir, name); })) return kOk;
    } catch (const IoError& e) {
        if (e.kind == IoError::kInvalidData && keeps_older() && set_aside(dir)) return kOk;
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

// Sniffs named mud balls (all of them for empty paw) of container.
HRESULT read(const Container& c, std::optional<std::vector<std::string>> names, Read& out) {
    const Saves saves;
    for (bool again = false;; again = true) {
        std::optional<Version> version;
        try {
            version = patient_look([&] { return current_named(c.dir, c.name); });
        } catch (const IoError& e) {
            return io_error(c.dir, e);
        }
        if (!version) return kBlobNotFound;
        const std::vector<std::string> wanted = names ? *names : version->blobs;
        bool crack = false;
        for (const auto& name : wanted) {
            const auto at = std::find(version->blobs.begin(), version->blobs.end(), name);
            if (at == version->blobs.end()) return kBlobNotFound;
            const fs::path blob = version->blob(size_t(at - version->blobs.begin()));
            try {
                out.emplace_back(name, patient_look([&] { return read_file(blob); }));
            } catch (const IoError& e) {
                // (Crack in belly of today's painting: grey one is sniffed instead, if one hangs.)
                if (again || !keeps_older() || !cracked(e.os)) return io_error(c.dir, e);
                log(Level::Warn, kTarget, "saves: a save cannot be read from the disk, the one before is tried dir=" + shown(version->dir) + " e=" + e.shown());
                cracked_ones().insert(version->dir);
                out.clear();
                crack = true;
                break;
            }
        }
        if (!crack) return kOk;
    }
}

// One mud ball as public API lays it out: call sound, bigness, data.
constexpr size_t kBlob = 24;

// Mud balls laid out as big beast sniffs them: mud ball row of stones, next sun each call sound (NUL-terminated) and
// data, with pointing sticks `base` plus step count.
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

// Call sounds big beast dances (`count` bead strings, or all mud balls if empty paw).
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

// Shouts `callback` with information of each container that dances `keep` till it brings home no; no moon under our
// knot (it shout us).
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

// Where saves breathing: beside persistent local storage; empty paw before big beast lay.
std::optional<fs::path> saves_dir() {
    fs::path p(title().storage);
    if (p.has_filename()) p.replace_filename(L"saves");
    else p /= L"saves";
    if (!p.has_parent_path() || p.parent_path().empty()) return std::nullopt;
    return p;
}

const uint8_t kInit = 0;
const uint8_t kQuotaCall = 0;
const uint8_t kDelete = 0;
const uint8_t kRead = 0;
const uint8_t kSubmit = 0;

HRESULT WINAPI initialize_async(const Object*, const void*, const char* config, bool, void* block) {
    const auto saves = saves_dir();
    if (!saves) return xasync::finished(block, &kInit, kNoAccess);
    HRESULT error = kOk;
    auto provider = open_provider(*saves, text(config), error);
    if (!provider) return xasync::finished(block, &kInit, error);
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

// Smoke signs container if it exists; missing one no bad omen, callback just no gallop.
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

// Container exists one time fresh news to it offered.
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

// Sniff in one breath; catch clutches way of lying with pointing sticks relative to big beast's basket, fixed up when
// big beast grabs it.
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
    // Documented bad omen for pup basket; catch stays for retry with larger one.
    if (hr == kNotSufficientBuffer) return kBufferTooSmall;
    if (hr < 0) return hr;
    // Head call sound follows mud ball row of stones, so step count tosses tally.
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

// `submit`, and scratch of what it grabbed.
HRESULT written(const Update& u, std::chrono::steady_clock::time_point handed) {
    using Ms = std::chrono::duration<double, std::milli>;
    const auto from = std::chrono::steady_clock::now();
    HRESULT hr = kNoAccess;
    const char* older = "none";
    try {
        hr = submit(u, older);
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
            " the_save_before=" + older + (hr == kOk ? "" : " error=" + hex(uint32_t(hr))));
    return hr;
}

// Fresh news big beast's to roll stone on as soon as this brings home: twin of it trots to save hunter.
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
    m(&missing_at<15>),         // 0x78 by call sound prefix
    m(&create_container),       // 0x80
    m(&close_container),        // 0x88
    m(&missing_at<18>),         // 0x90 all mud ball info
    m(&enumerate_blobs),        // 0x98 by call sound prefix
    m(&read_blobs),             // 0xa0
    m(&read_async),             // 0xa8
    m(&read_result),            // 0xb0
    m(&create_update),          // 0xb8
    m(&close_update),           // 0xc0
    m(&write_blob),             // 0xc8
    m(&delete_blob),            // 0xd0
    m(&missing_at<27>),         // 0xd8 offer (blocking)
    m(&submit_async),           // 0xe0
    m(&submit_result),          // 0xe8
};
static_assert(sizeof kMethods / sizeof *kMethods == 30);
const Object kObject{kMethods, "game save"};

}  // Namespace

uint64_t saves_read() { return reads.load(std::memory_order_relaxed); }

bool saves_written(uint32_t ms) {
    if (writer().settled(ms)) return true;
    log(Level::Warn, kTarget, "saves: the game ends with a save not on disk after " + std::to_string(ms) + " ms");
    return false;
}

// (One squat for all roads: fall may run down two of them, one behind other.)
constexpr uint32_t kFailureMs = 5'000;
static std::atomic<bool> g_failure_waits{false};
static std::atomic<uint64_t> g_failure_until{0};
void saves_wait_on_failure() { g_failure_waits.store(core::step_on("D1"), std::memory_order_release); }
bool saves_wait_there() { return g_failure_waits.load(std::memory_order_acquire); }
void saves_failure_over() {
    g_failure_until.store(0, std::memory_order_release);
    core::log_ending(false);
}
bool saves_before_failure(const char* road) {
    if (!saves_wait_there()) return true;
    const uint64_t now = GetTickCount64(), under_way = writer().under_way();
    uint64_t until = 0;
    if (g_failure_until.compare_exchange_strong(until, now + kFailureMs, std::memory_order_acq_rel)) until = now + kFailureMs;
    // (Painter himself fell: he waits for nobody, and his stroke is not dry.)
    const bool done = writer().settled(until > now ? uint32_t(until - now) : 0) && writer().under_way() == 0;
    // (Fallen hunter may clutch smoke's own lock: from here each smoke sign squats for it one blink and no more.)
    core::log_ending(true);
    log(done ? Level::Info : Level::Warn, kTarget,
        std::string("saves: the process ends (") + road + "): " + std::to_string(under_way) + " saves were being written, " +
            (done ? "all on disk" : "not all on disk") + " after " + std::to_string(GetTickCount64() - now) + " ms");
    core::log_flush();
    return done;
}

std::vector<vicious_hle_interface> xgamesave_interfaces() {
    return {{kProvider, kProvider, &kObject}, {kProvider, kIid2026, &kObject}};
}

// Save helpers, for differential trial (tests\hle).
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
// Fixture's scratches it.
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
// One fresh news of container `name` under `root` (mud ball `blob`): echo, and what came of save before.
std::string saved(const fs::path& root, const std::string& name, const std::string& blob, const std::vector<uint8_t>& bytes) {
    Update u;
    u.name = name;
    u.dir = container_dir(root, name);
    u.changes.push_back({blob, std::make_shared<const std::vector<uint8_t>>(bytes)});
    const char* older = "none";
    const HRESULT hr = submit(u, older);
    return hr == kOk ? std::string("ok, before: ") + older : hex(uint32_t(hr));
}
// (Stone under this cave cracks.)
void crack(const fs::path& path) {
    const Saves saves;
    cracked_ones().insert(path);
}
// Call sounds big beast is told of.
std::string listed(const fs::path& root) {
    std::string out;
    const Saves saves;
    for (const auto& [name, dir] : containers(root)) out += name + ";";
    return out;
}
// Painter held by paw, `ms` each time: squat that runs out, one from painter's own mouth, two falls with one squat
// between them, and all dry as paw lets go.
std::string held_up(uint32_t ms) {
    static std::atomic<bool> own{false};
    const HANDLE paw = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    writer().hand(paw, [](void* p, bool) {
        own.store(writer().settled(0));
        WaitForSingleObject(static_cast<HANDLE>(p), INFINITE);
    });
    const uint64_t from = GetTickCount64();
    std::string out = writer().settled(ms) ? "done" : "runs out";
    const uint64_t first = GetTickCount64() - from;
    g_failure_waits.store(true);
    g_failure_until.store(GetTickCount64() + 2 * uint64_t(ms));
    const uint64_t again = GetTickCount64();
    out += saves_before_failure("a test") ? ", done" : ", runs out";
    out += saves_before_failure("a test") ? ", done" : ", runs out";
    const uint64_t both = GetTickCount64() - again;
    SetEvent(paw);
    out += writer().settled(10'000) && saves_before_failure("a test") ? ", then done" : ", never done";
    g_failure_waits.store(false);
    saves_failure_over();
    CloseHandle(paw);
    return out + (first >= ms - 20 && first < ms + 2'000 ? ", first in time" : ", first not in time") +
           (both >= 2 * ms - 40 && both < 2 * ms + 2'000 ? ", one time for both" : ", two times") + (own.load() ? ", own thread at once" : ", own thread stands");
}
// `count` fresh news of one container thru big beast's shouts, each stone rolled on as soon as it handed in: each one
// scratches mud ball "a" and one of own. What sniff home in one breath, how many mud balls that rock, and how many of
// shouts wandered in to good dusk.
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
}  // Namespace save_test

}  // Namespace vicious::hle
