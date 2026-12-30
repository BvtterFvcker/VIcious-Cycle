// The Windows file cache warmed with what the last run read
// (VICIOUS_READ_WARM; default on; `0` off).
//
// Each run notes, in the order first read, the 1 MiB pieces of the files its
// DirectStorage reads come from (the file's path on the host, the piece's
// number), at most as many as the PC has RAM (most_pieces), and writes the
// list into the cache folder
// every 30 s while it grows and at exit: this run's pieces first, then the
// last list's pieces this run did not read, so a short run does not lose a
// long one's tail. The next run, as soon as the cache folder is known (before
// the title's first request), one thread reads those pieces in that order
// into a scratch buffer at low I/O priority, so the title's own reads of them
// come from memory instead of the drive, and says what it did when it ends.
//
// How much it reads: VICIOUS_READ_WARM_MB=<MB> (the launcher's pick; 0 reads
// nothing); unset, the RAM the PC has less 16 GB, at least 2 GB (the RAM
// installed, not what Windows calls free at the moment).
//
// Pieces the decoded-result store serves are never read from their files,
// so they are not noted: the list holds what was read from the drive.
#include "hle/readwarm.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "hle/common.h"
#include "core/pc.h"

namespace vicious::hle::readwarm {
namespace {

constexpr std::string_view kTarget = "dstorage";
constexpr uint32_t kMagic = 0x31575256;  // "VRW1"
constexpr uint32_t kPieceShift = 20;
constexpr uint32_t kWriteMs = 30'000;
constexpr wchar_t kName[] = L"read-warm.bin";

bool on() {
    static const bool on = [] {
        const auto v = env_trimmed("VICIOUS_READ_WARM");
        return !(v && (*v == "0" || *v == "off"));
    }();
    return on;
}

// The RAM the PC has, in bytes: what is installed, else what Windows sees.
uint64_t ram_installed() {
    ULONGLONG kb = 0;
    if (GetPhysicallyInstalledSystemMemory(&kb) && kb != 0) return uint64_t(kb) << 10;
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    return core::memory_status(&mem) ? uint64_t(mem.ullTotalPhys) : 0;
}

// The most pieces the list keeps and a run reads ahead: as many 1 MiB pieces
// as the PC has RAM (at least 2 GiB of them).
size_t most_pieces() {
    static const size_t most = size_t(std::max<uint64_t>(ram_installed() >> kPieceShift, 2048));
    return most;
}

// The bytes read ahead at most, and where that figure comes from.
std::pair<uint64_t, std::string> budget_of() {
    if (const auto v = env_trimmed("VICIOUS_READ_WARM_MB")) {
        char* end = nullptr;
        const unsigned long long mb = std::strtoull(v->c_str(), &end, 10);
        if (end && *end == '\0' && !v->empty())
            return {uint64_t(mb) << 20, "VICIOUS_READ_WARM_MB, the launcher's pick"};
    }
    constexpr uint64_t kGiB = uint64_t(1) << 30;
    const uint64_t ram = ram_installed();
    const uint64_t budget = std::max<uint64_t>(2 * kGiB, ram > 16 * kGiB ? ram - 16 * kGiB : 0);
    return {budget, "the PC's " + fixed(double(ram) / double(kGiB), 1) + " GB of RAM less 16 GB, at least 2 GB"};
}

uint64_t key(uint32_t file, uint32_t piece) { return uint64_t(file) << 32 | piece; }
uint32_t file_part(uint64_t k) { return uint32_t(k >> 32); }
uint32_t piece_part(uint64_t k) { return uint32_t(k); }

struct State {
    std::mutex lock;
    std::vector<std::wstring> paths;
    std::unordered_map<std::wstring, uint32_t> ids;
    // This run's pieces, in the order first read.
    std::unordered_set<uint64_t> seen;
    std::vector<uint64_t> order;
    // The last run's list (its files numbered among this run's).
    std::vector<uint64_t> last;
    std::wstring file;  // where the list is written (empty: not known yet)
    bool dirty = false;
};

State& state() {
    static State* s = new State;  // never destroyed: the exit write may run late
    return *s;
}

std::atomic<bool> g_full{false};
std::atomic<bool> g_started{false};

uint32_t id_locked(State& s, const std::wstring& path) {
    const auto it = s.ids.find(path);
    if (it != s.ids.end()) return it->second;
    const uint32_t id = uint32_t(s.paths.size());
    s.paths.push_back(path);
    s.ids.emplace(path, id);
    return id;
}

// ---- the list file ----

void put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i)));
}
void put64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(uint8_t(v >> (8 * i)));
}

struct Reader {
    const uint8_t* at;
    const uint8_t* end;
    bool ok = true;
    uint32_t u32() {
        if (end - at < 4) {
            ok = false;
            return 0;
        }
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= uint32_t(at[i]) << (8 * i);
        at += 4;
        return v;
    }
    uint64_t u64() {
        const uint64_t lo = u32();
        return lo | uint64_t(u32()) << 32;
    }
};

std::vector<uint8_t> whole_file(const std::wstring& path) {
    std::vector<uint8_t> out;
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart < (64ll << 20)) {
        out.resize(size_t(size.QuadPart));
        DWORD n = 0;
        if (!ReadFile(h, out.data(), DWORD(out.size()), &n, nullptr) || n != out.size()) out.clear();
    }
    CloseHandle(h);
    return out;
}

// Loads the last run's list into s.last (s locked).
void load_locked(State& s, const std::wstring& path) {
    const std::vector<uint8_t> bytes = whole_file(path);
    if (bytes.empty()) return;
    Reader r{bytes.data(), bytes.data() + bytes.size()};
    if (r.u32() != kMagic) return;
    const uint32_t files = r.u32();
    std::vector<uint32_t> as(files, kNone);
    for (uint32_t i = 0; i < files && r.ok; ++i) {
        const uint32_t len = r.u32();
        if (!r.ok || len > 32768 || size_t(r.end - r.at) < size_t(len) * 2) {
            r.ok = false;
            break;
        }
        std::wstring p(len, L'\0');
        std::memcpy(p.data(), r.at, size_t(len) * 2);
        r.at += size_t(len) * 2;
        as[i] = id_locked(s, p);
    }
    const uint32_t n = r.u32();
    if (!r.ok || n > (1u << 26)) return;
    s.last.reserve(std::min<size_t>(n, most_pieces()));
    for (uint32_t i = 0; i < n && s.last.size() < most_pieces(); ++i) {
        const uint64_t k = r.u64();
        if (!r.ok) break;
        if (file_part(k) >= files) continue;
        s.last.push_back(key(as[file_part(k)], piece_part(k)));
    }
}

// Writes the list (this run's pieces, then the last list's others) when it
// changed. Takes the lock itself.
void write_list() {
    State& s = state();
    std::vector<uint8_t> out;
    std::wstring file;
    {
        std::lock_guard g(s.lock);
        if (!s.dirty || s.file.empty()) return;
        s.dirty = false;
        file = s.file;
        std::vector<uint64_t> list = s.order;
        for (const uint64_t k : s.last) {
            if (list.size() >= most_pieces()) break;
            if (!s.seen.contains(k)) list.push_back(k);
        }
        put32(out, kMagic);
        put32(out, uint32_t(s.paths.size()));
        for (const auto& p : s.paths) {
            put32(out, uint32_t(p.size()));
            const auto* b = reinterpret_cast<const uint8_t*>(p.data());
            out.insert(out.end(), b, b + p.size() * 2);
        }
        put32(out, uint32_t(list.size()));
        for (const uint64_t k : list) put64(out, k);
    }
    const std::wstring part = file + L".part";
    const HANDLE h = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD n = 0;
    const bool done = WriteFile(h, out.data(), DWORD(out.size()), &n, nullptr) && n == out.size();
    CloseHandle(h);
    if (!done || !MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(part.c_str());
}

void writer() {
    for (;;) {
        Sleep(kWriteMs);
        write_list();
    }
}

void at_exit() { write_list(); }

// ---- the warming ----

void warm(std::vector<uint64_t> list, std::vector<std::wstring> paths) {
    SetThreadDescription(GetCurrentThread(), L"vicious-read-warm");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    const auto [asked, why] = budget_of();
    const uint64_t budget = std::min<uint64_t>(asked, uint64_t(most_pieces()) << kPieceShift);
    if (budget == 0) {
        log(Level::Info, kTarget, "read warm: nothing read ahead (" + why + ": 0)");
        return;
    }
    constexpr DWORD kPiece = 1u << kPieceShift;
    void* buffer = VirtualAlloc(nullptr, kPiece, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buffer) return;
    log(Level::Info, kTarget,
        "read warm (VICIOUS_READ_WARM): the last run read " + std::to_string(list.size()) + " MiB from " +
            std::to_string(paths.size()) + " files; reading up to " + std::to_string(budget >> 20) +
            " MiB of it ahead at low priority (" + why + "; VICIOUS_READ_WARM=0 turns it off)");
    const auto began = std::chrono::steady_clock::now();
    std::unordered_map<uint32_t, HANDLE> open;
    uint64_t bytes = 0, pieces = 0, missing = 0, failed = 0;
    for (const uint64_t k : list) {
        if (bytes >= budget) break;
        const uint32_t f = file_part(k);
        if (f >= paths.size()) continue;
        auto it = open.find(f);
        if (it == open.end()) {
            HANDLE h = CreateFileW(paths[f].c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                ++missing;
            } else {
                FILE_IO_PRIORITY_HINT_INFO hint{};
                hint.PriorityHint = IoPriorityHintLow;
                SetFileInformationByHandle(h, FileIoPriorityHintInfo, &hint, sizeof(hint));
            }
            it = open.emplace(f, h).first;
        }
        if (it->second == INVALID_HANDLE_VALUE) continue;
        const uint64_t at = uint64_t(piece_part(k)) << kPieceShift;
        OVERLAPPED ov{};
        ov.Offset = DWORD(at);
        ov.OffsetHigh = DWORD(at >> 32);
        DWORD n = 0;
        if (!ReadFile(it->second, buffer, kPiece, &n, &ov) && GetLastError() != ERROR_HANDLE_EOF) {
            ++failed;
            continue;
        }
        bytes += n;
        ++pieces;
    }
    for (const auto& [f, h] : open)
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    VirtualFree(buffer, 0, MEM_RELEASE);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    log(Level::Info, kTarget,
        "read warm: " + std::to_string(pieces) + " pieces read ahead (" + fixed(double(bytes) / 1e6, 0) + " MB) in " +
            fixed(seconds, 1) + " s; files not found " + std::to_string(missing) + ", reads failed " +
            std::to_string(failed));
}

}  // namespace

void start(const std::wstring& dir) {
    if (!on() || dir.empty() || g_started.exchange(true)) return;
    std::wstring file = dir;
    if (file.back() != L'\\' && file.back() != L'/') file += L'\\';
    file += kName;
    std::vector<uint64_t> list;
    std::vector<std::wstring> paths;
    {
        State& s = state();
        std::lock_guard g(s.lock);
        s.file = file;
        load_locked(s, file);
        list = s.last;
        paths = s.paths;
        if (!s.order.empty()) s.dirty = true;
    }
    std::atexit(at_exit);
    std::thread(writer).detach();
    if (list.empty()) {
        log(Level::Info, kTarget,
            "read warm (VICIOUS_READ_WARM): no list from a run before; this run's reads are noted for the next");
        return;
    }
    std::thread(warm, std::move(list), std::move(paths)).detach();
}

uint32_t file_of(HANDLE handle) {
    if (!on() || handle == INVALID_HANDLE_VALUE || !handle) return kNone;
    wchar_t buf[1024];
    const DWORD n = GetFinalPathNameByHandleW(handle, buf, DWORD(std::size(buf)), FILE_NAME_NORMALIZED);
    if (n == 0 || n >= std::size(buf)) return kNone;
    State& s = state();
    std::lock_guard g(s.lock);
    return id_locked(s, std::wstring(buf, n));
}

void read(uint32_t file, uint64_t offset, uint64_t len) {
    if (file == kNone || len == 0 || g_full.load(std::memory_order_relaxed)) return;
    const uint64_t first = offset >> kPieceShift, last = (offset + len - 1) >> kPieceShift;
    State& s = state();
    std::lock_guard g(s.lock);
    for (uint64_t p = first; p <= last; ++p) {
        if (s.order.size() >= most_pieces()) {
            g_full.store(true, std::memory_order_relaxed);
            return;
        }
        if (p > UINT32_MAX) return;
        if (s.seen.insert(key(file, uint32_t(p))).second) {
            s.order.push_back(key(file, uint32_t(p)));
            s.dirty = true;
        }
    }
}

}  // namespace vicious::hle::readwarm
