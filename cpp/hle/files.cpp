// Virtual drives over host folders: on the console, title storage is a drive
// of its own, and titles build paths on that assumption.
//
// Every title import that takes a path is bound here. A path on a virtual
// drive (X:\.., X:/.., X:, \\?\X:\..) is rewritten to the host folder behind
// it and handed to the host's own function; any other path goes to the host
// unchanged. A rewritten narrow path goes to the host's wide twin, so host
// folders outside the ANSI code page work; never to our own wide wrapper,
// which would rewrite the host path a second time when its drive letter is
// mounted too. Letters are chosen among those the host does not use, so no
// host drive is hidden.
#include "hle/files.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/calltimes.h"
#include "hle/common.h"
#include "hle/registry.h"
#include "hle/gpuside.h"

// The call times (VICIOUS_CALL_TIMES) of the exports below.
namespace ct = vicious::core::calltimes;

namespace vicious::hle::files {
namespace {

constexpr std::string_view kTarget = "files";

using Handle = HANDLE;
using File = void*;

// Mounted drives: upper-case letter and host root (no trailing separator).
std::mutex g_drives_lock;
std::vector<std::pair<wchar_t, std::wstring>> g_drives;

bool separator(wchar_t c) { return c == L'\\' || c == L'/'; }
constexpr std::wstring_view kVerbatim = L"\\\\?\\";

// Host paths from this length on take the \\?\ form, which lifts the host's
// MAX_PATH limit (248 characters for a directory, 260 for a file).
constexpr size_t kLong = 248;

// `root` absolute, without trailing separators (a drive root keeps its own).
std::wstring root_wide(const std::wstring& root) {
    std::wstring out = root;
    if (!root.empty() && root.rfind(kVerbatim, 0) != 0) {
        const DWORD n = GetFullPathNameW(root.c_str(), 0, nullptr, nullptr);
        if (n) {
            std::wstring full(n, L'\0');
            const DWORD m = GetFullPathNameW(root.c_str(), n, full.data(), nullptr);
            if (m && m < n) {
                full.resize(m);
                out = full;
            }
        }
    }
    while (out.size() > 3 && separator(out.back())) out.pop_back();
    return out;
}

// `root` and the title's `tail` as a \\?\ path. That form turns off the
// host's own clean-up, so / becomes \ and . and .. are resolved here (..
// stops at the root).
std::wstring verbatim(const std::wstring& root, std::wstring_view tail) {
    std::wstring out;
    if (root.rfind(kVerbatim, 0) == 0) out = root;
    else if (root.rfind(L"\\\\", 0) == 0) out = std::wstring(kVerbatim) + L"UNC\\" + root.substr(2);
    else out = std::wstring(kVerbatim) + root;
    while (!out.empty() && out.back() == L'\\') out.pop_back();
    std::vector<std::wstring_view> parts;
    size_t from = 0;
    for (size_t i = 0; i <= tail.size(); ++i) {
        if (i < tail.size() && !separator(tail[i])) continue;
        const std::wstring_view part = tail.substr(from, i - from);
        from = i + 1;
        if (part.empty() || part == L".") continue;
        if (part == L"..") {
            if (!parts.empty()) parts.pop_back();
            continue;
        }
        parts.push_back(part);
    }
    for (const auto part : parts) {
        out += L'\\';
        out += part;
    }
    return out;
}

void trace(std::wstring_view path, const std::optional<std::wstring>& host) {
    if (!enabled(Level::Trace, kTarget)) return;
    std::string line = "title path: passed to the host path=" + utf8(path);
    if (host) line += " host=" + as_quoted(utf8(std::wstring_view(*host).substr(0, host->size() - 1)));
    log(Level::Trace, kTarget, line);
}

// A title's wide path: the host path when it is on a virtual drive, else the
// title's own pointer.
struct Wide {
    const wchar_t* title;
    std::optional<std::wstring> host;
    const wchar_t* ptr() const { return host ? host->c_str() : title; }
};

Wide wide(const wchar_t* path) {
    if (!path) return {path, std::nullopt};
    const std::wstring_view p(path);
    auto host = translate(p);
    trace(p, host);
    return {path, std::move(host)};
}

// A narrow path (ANSI code page, as the host decodes it) on a virtual drive,
// as a wide host path.
std::optional<std::wstring> narrow_path(const char* path) {
    if (!path) return std::nullopt;
    const std::string_view bytes(path);
    // The drive part is ASCII in every code page; only candidates are decoded.
    std::string_view rest = bytes;
    if (rest.rfind("\\\\?\\", 0) == 0) rest.remove_prefix(4);
    const bool candidate = rest.size() >= 2 && rest[1] == ':' &&
                           ((rest[0] >= 'a' && rest[0] <= 'z') || (rest[0] >= 'A' && rest[0] <= 'Z'));
    if (!candidate) {
        if (enabled(Level::Trace, kTarget)) {
            std::string lossy;
            for (const unsigned char c : bytes) lossy += c < 0x80 ? char(c) : '?';
            log(Level::Trace, kTarget, "title path: passed to the host path=" + lossy);
        }
        return std::nullopt;
    }
    if (bytes.size() > size_t(INT32_MAX)) return std::nullopt;
    const int len = int(bytes.size());
    const int n = MultiByteToWideChar(CP_ACP, 0, bytes.data(), len, nullptr, 0);
    if (n < 0) return std::nullopt;
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_ACP, 0, bytes.data(), len, w.data(), n);
    auto host = translate(w);
    trace(w, host);
    return host;
}

// An ASCII mode string ("rb", "w, ccs=UTF-8") for a wide CRT call.
std::wstring widen(const char* mode) {
    std::wstring out;
    if (mode)
        for (const char* p = mode; *p; ++p) out += wchar_t(static_cast<unsigned char>(*p));
    return out;
}

#define HOST(dll, name, type) host<type>(dll, name)

// ---- the package is read only ----

// The drive the title's own files are on (run.cpp mounts them there). On the
// console nothing of it can be changed, so here a call that would create,
// write, delete, move or mark something on it is refused with the console's
// error (VICIOUS_PACKAGE_READ_ONLY=0 lets it through).
constexpr wchar_t kPackageDrive = L'G';

bool package_kept() {
    static const bool on = [] {
        const auto v = env_trimmed("VICIOUS_PACKAGE_READ_ONLY");
        return !(v && (*v == "0" || *v == "off"));
    }();
    return on;
}

// Whether a title path (wide or narrow) is on the package's drive.
template <class C>
bool on_package(const C* p) {
    if (!p) return false;
    if (p[0] == C('\\') && p[1] == C('\\') && p[2] == C('?') && p[3] == C('\\')) p += 4;
    return (p[0] == C(kPackageDrive) || p[0] == C(kPackageDrive - L'A' + L'a')) && p[1] == C(':');
}

// Whether the call `what`, which would change `path`, is refused; the last
// error is set then.
template <class C>
bool refused(const C* path, const char* what) {
    if (!on_package(path) || !package_kept()) return false;
    static std::atomic<uint64_t> times{0};
    const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    if ((n & (n - 1)) == 0) {
        std::string text;
        if constexpr (sizeof(C) == 1) text = path;
        else text = utf8(std::wstring_view(path));
        log(Level::Warn, kTarget,
            std::string("the title's own folder cannot be changed, as on the console (VICIOUS_PACKAGE_READ_ONLY): ") + what +
                " refused count=" + std::to_string(n) + " path=" + as_quoted(text));
    }
    SetLastError(ERROR_ACCESS_DENIED);
    return true;
}

// The same for a call of the C runtime, whose error is its errno.
template <class C>
bool crt_refused(const C* path, const char* what) {
    if (!refused(path, what)) return false;
    using F = int*(__cdecl*)();
    static const F f = HOST("ucrtbase.dll", "_errno", F);
    *f() = EACCES;
    return true;
}

// Whether opening with this access and disposition may change the file.
bool opens_to_change(DWORD access, DWORD disposition, DWORD flags) {
    constexpr DWORD change = GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES |
                             FILE_WRITE_EA | DELETE | WRITE_DAC | WRITE_OWNER;
    return (access & change) != 0 || disposition == CREATE_NEW || disposition == CREATE_ALWAYS ||
           disposition == TRUNCATE_EXISTING || (flags & FILE_FLAG_DELETE_ON_CLOSE) != 0;
}

// Whether a C mode string ("w", "a", "r+b") writes.
template <class C>
bool mode_changes(const C* mode) {
    for (; mode && *mode && *mode != C(','); ++mode)
        if (*mode == C('w') || *mode == C('a') || *mode == C('+')) return true;
    return false;
}

// ---- kernel32 and its file API sets ----

// A title open that only reads
// loses FILE_FLAG_NO_BUFFERING, so its reads go through the Windows file
// cache (a second read of the same bytes, and the pieces the read warm read
// ahead, come from memory; buffered reads need no sector alignment either).
// Opens that may write keep the flag.
constexpr DWORD kWrites = GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA;
std::atomic<uint64_t> g_buffered{0};

DWORD buffered(DWORD access, DWORD flags) {
    if (!(flags & FILE_FLAG_NO_BUFFERING) || (access & kWrites)) return flags;
    if (g_buffered.fetch_add(1, std::memory_order_relaxed) == 0)
        log(Level::Info, kTarget,
            "files: the title's first open for reading with no buffering, opened buffered (through the file cache)");
    return flags & ~DWORD(FILE_FLAG_NO_BUFFERING);
}

// The share mode of an open: one that only reads a file of the package also
// lets another program keep it open for writing (a virus scanner or a
// download client that holds it would fail the open otherwise).
template <class C>
DWORD shared(const C* path, DWORD access, DWORD share, DWORD disposition) {
    return !(access & kWrites) && disposition == OPEN_EXISTING && on_package(path) ? share | FILE_SHARE_WRITE : share;
}

Handle WINAPI create_file_w(const wchar_t* path, DWORD access, DWORD share, void* security, DWORD disposition,
                            DWORD flags, Handle tmpl) {
    using F = Handle(WINAPI*)(const wchar_t*, DWORD, DWORD, void*, DWORD, DWORD, Handle);
    static const F f = HOST("kernel32.dll", "CreateFileW", F);
    if (opens_to_change(access, disposition, flags) && refused(path, "CreateFileW")) return INVALID_HANDLE_VALUE;
    const Wide p = wide(path);
    return f(p.ptr(), access, shared(path, access, share, disposition), security, disposition, buffered(access, flags), tmpl);
}

Handle WINAPI create_file_a(const char* path, DWORD access, DWORD share, void* security, DWORD disposition,
                            DWORD flags, Handle tmpl) {
    if (opens_to_change(access, disposition, flags) && refused(path, "CreateFileA")) return INVALID_HANDLE_VALUE;
    if (const auto p = narrow_path(path)) {
        using F = Handle(WINAPI*)(const wchar_t*, DWORD, DWORD, void*, DWORD, DWORD, Handle);
        static const F f = HOST("kernel32.dll", "CreateFileW", F);
        return f(p->c_str(), access, shared(path, access, share, disposition), security, disposition,
                 buffered(access, flags), tmpl);
    }
    using F = Handle(WINAPI*)(const char*, DWORD, DWORD, void*, DWORD, DWORD, Handle);
    static const F f = HOST("kernel32.dll", "CreateFileA", F);
    return f(path, access, share, security, disposition, buffered(access, flags), tmpl);
}

// Used by Bink.
Handle WINAPI create_file2(const wchar_t* path, DWORD access, DWORD share, DWORD disposition, void* params) {
    using F = Handle(WINAPI*)(const wchar_t*, DWORD, DWORD, DWORD, void*);
    static const F f = HOST("kernel32.dll", "CreateFile2", F);
    const Wide p = wide(path);
    auto* given = static_cast<CREATEFILE2_EXTENDED_PARAMETERS*>(params);
    const DWORD asked = given && given->dwSize >= sizeof(CREATEFILE2_EXTENDED_PARAMETERS) ? given->dwFileFlags : 0;
    if (opens_to_change(access, disposition, asked) && refused(path, "CreateFile2")) return INVALID_HANDLE_VALUE;
    share = shared(path, access, share, disposition);
    if (given && given->dwSize >= sizeof(CREATEFILE2_EXTENDED_PARAMETERS)) {
        const DWORD flags = buffered(access, given->dwFileFlags);
        if (flags != given->dwFileFlags) {
            CREATEFILE2_EXTENDED_PARAMETERS copy = *given;
            copy.dwFileFlags = flags;
            return f(p.ptr(), access, share, disposition, &copy);
        }
    }
    return f(p.ptr(), access, share, disposition, params);
}

// One wide path in, the rest passed on: the common shape.
template <class R, const char* Name, class... A>
R WINAPI wide_call(const wchar_t* path, A... rest) {
    using F = R(WINAPI*)(const wchar_t*, A...);
    static const F f = HOST("kernel32.dll", Name, F);
    const Wide p = wide(path);
    return f(p.ptr(), rest...);
}

// A narrow path rewritten to the wide twin, else passed to the narrow one.
template <class R, const char* NameA, const char* NameW, class... A>
R WINAPI narrow_call(const char* path, A... rest) {
    if (const auto p = narrow_path(path)) {
        using F = R(WINAPI*)(const wchar_t*, A...);
        static const F f = HOST("kernel32.dll", NameW, F);
        return f(p->c_str(), rest...);
    }
    using F = R(WINAPI*)(const char*, A...);
    static const F f = HOST("kernel32.dll", NameA, F);
    return f(path, rest...);
}

// The same for calls that change what the path names.
template <const char* Name, class... A>
BOOL WINAPI wide_change(const wchar_t* path, A... rest) {
    return refused(path, Name) ? FALSE : wide_call<BOOL, Name, A...>(path, rest...);
}
template <const char* NameA, const char* NameW, class... A>
BOOL WINAPI narrow_change(const char* path, A... rest) {
    return refused(path, NameA) ? FALSE : narrow_call<BOOL, NameA, NameW, A...>(path, rest...);
}

constexpr char kDeleteFileA[] = "DeleteFileA";
constexpr char kDeleteFileW[] = "DeleteFileW";
constexpr char kRemoveDirectoryW[] = "RemoveDirectoryW";
constexpr char kSetFileAttributesW[] = "SetFileAttributesW";
constexpr char kGetFileAttributesA[] = "GetFileAttributesA";
constexpr char kGetFileAttributesW[] = "GetFileAttributesW";
constexpr char kCreateDirectoryW[] = "CreateDirectoryW";
constexpr char kGetFileAttributesExW[] = "GetFileAttributesExW";
constexpr char kGetDiskFreeSpaceExW[] = "GetDiskFreeSpaceExW";
constexpr char kFindFirstFileW[] = "FindFirstFileW";
constexpr char kFindFirstFileExW[] = "FindFirstFileExW";
constexpr char kSetCurrentDirectoryA[] = "SetCurrentDirectoryA";
constexpr char kSetCurrentDirectoryW[] = "SetCurrentDirectoryW";

// A folder that is there already answers so, on the package's drive too.
BOOL WINAPI create_directory_w(const wchar_t* path, void* security) {
    if (on_package(path) && package_kept()) {
        const Wide p = wide(path);
        if (GetFileAttributesW(p.ptr()) == INVALID_FILE_ATTRIBUTES && refused(path, "CreateDirectoryW")) return FALSE;
    }
    return wide_call<BOOL, kCreateDirectoryW, void*>(path, security);
}

// Wants a volume root: a virtual drive answers for the host volume its folder
// is on.
BOOL WINAPI get_disk_free_space_w(const wchar_t* root, DWORD* sectors_per_cluster, DWORD* bytes_per_sector,
                                  DWORD* free_clusters, DWORD* clusters) {
    using F = BOOL(WINAPI*)(const wchar_t*, DWORD*, DWORD*, DWORD*, DWORD*);
    static const F f = HOST("kernel32.dll", "GetDiskFreeSpaceW", F);
    Wide p = wide(root);
    if (p.host && p.host->size() >= 3 && (*p.host)[1] == L':' && separator((*p.host)[2]))
        *p.host = std::wstring{(*p.host)[0], L':', (*p.host)[2]};
    return f(p.ptr(), sectors_per_cluster, bytes_per_sector, free_clusters, clusters);
}

BOOL WINAPI move_file_ex_w(const wchar_t* from, const wchar_t* to, DWORD flags) {
    using F = BOOL(WINAPI*)(const wchar_t*, const wchar_t*, DWORD);
    static const F f = HOST("kernel32.dll", "MoveFileExW", F);
    if (refused(from, "MoveFileExW") || refused(to, "MoveFileExW")) return FALSE;
    const Wide a = wide(from), b = wide(to);
    return f(a.ptr(), b.ptr(), flags);
}

// ---- the C runtime (ucrtbase, which the title's CRT imports bind to) ----

template <class R, const char* Name, class... A>
R __cdecl crt_wide(const wchar_t* path, A... rest) {
    using F = R(__cdecl*)(const wchar_t*, A...);
    static const F f = HOST("ucrtbase.dll", Name, F);
    const Wide p = wide(path);
    return f(p.ptr(), rest...);
}

template <class R, const char* NameA, const char* NameW, class... A>
R __cdecl crt_narrow(const char* path, A... rest) {
    if (const auto p = narrow_path(path)) {
        using F = R(__cdecl*)(const wchar_t*, A...);
        static const F f = HOST("ucrtbase.dll", NameW, F);
        return f(p->c_str(), rest...);
    }
    using F = R(__cdecl*)(const char*, A...);
    static const F f = HOST("ucrtbase.dll", NameA, F);
    return f(path, rest...);
}

constexpr char kWfopen[] = "_wfopen";
constexpr char kWfsopen[] = "_wfsopen";
constexpr char kWopen[] = "_wopen";
constexpr char kOpen[] = "_open";
constexpr char kWstat64[] = "_wstat64";
constexpr char kStat64i32[] = "_stat64i32";
constexpr char kWstat64i32[] = "_wstat64i32";
constexpr char kRemove[] = "remove";
constexpr char kWremove[] = "_wremove";
constexpr char kWchmod[] = "_wchmod";
constexpr char kWutime64[] = "_wutime64";

File __cdecl wfopen(const wchar_t* path, const wchar_t* mode) {
    if (mode_changes(mode) && crt_refused(path, kWfopen)) return nullptr;
    return crt_wide<File, kWfopen, const wchar_t*>(path, mode);
}

File __cdecl wfsopen(const wchar_t* path, const wchar_t* mode, int share) {
    if (mode_changes(mode) && crt_refused(path, kWfsopen)) return nullptr;
    return crt_wide<File, kWfsopen, const wchar_t*, int>(path, mode, share);
}

int __cdecl remove_narrow(const char* path) {
    return crt_refused(path, kRemove) ? -1 : crt_narrow<int, kRemove, kWremove>(path);
}

int __cdecl wfopen_s(File* out, const wchar_t* path, const wchar_t* mode) {
    if (out && mode_changes(mode) && crt_refused(path, "_wfopen_s")) {
        *out = nullptr;
        return EACCES;
    }
    using F = int(__cdecl*)(File*, const wchar_t*, const wchar_t*);
    static const F f = HOST("ucrtbase.dll", "_wfopen_s", F);
    const Wide p = wide(path);
    return f(out, p.ptr(), mode);
}

File __cdecl fopen_narrow(const char* path, const char* mode) {
    if (mode_changes(mode) && crt_refused(path, "fopen")) return nullptr;
    if (const auto p = narrow_path(path)) {
        using F = File(__cdecl*)(const wchar_t*, const wchar_t*);
        static const F f = HOST("ucrtbase.dll", "_wfopen", F);
        return f(p->c_str(), widen(mode).c_str());
    }
    using F = File(__cdecl*)(const char*, const char*);
    static const F f = HOST("ucrtbase.dll", "fopen", F);
    return f(path, mode);
}

int __cdecl fopen_s_narrow(File* out, const char* path, const char* mode) {
    if (out && mode_changes(mode) && crt_refused(path, "fopen_s")) {
        *out = nullptr;
        return EACCES;
    }
    if (const auto p = narrow_path(path)) {
        using F = int(__cdecl*)(File*, const wchar_t*, const wchar_t*);
        static const F f = HOST("ucrtbase.dll", "_wfopen_s", F);
        return f(out, p->c_str(), widen(mode).c_str());
    }
    using F = int(__cdecl*)(File*, const char*, const char*);
    static const F f = HOST("ucrtbase.dll", "fopen_s", F);
    return f(out, path, mode);
}

// ---- kernel reads into title memory ----
//
// The GPU side leaves blocks of title GPU buffers read-only to see the
// title's next write, and the kernel's writes fail there instead of faulting
// into its handler; the title's synchronous reads (title+0x313fc0) read
// straight into 4 KiB-aligned destinations and retry a failed ReadFile
// forever. So the destination is opened first. A block guarded again before
// the kernel writes it fails that ReadFile, and the title's retry opens it
// again; fread has no such retry and reads beside instead.

// The stall watcher's kind for a read (as it numbers its waits).
constexpr uint32_t kStallReadFile = 6;

struct Read {
    HANDLE file;
    uint8_t* buffer;
    DWORD len;
    DWORD* read;
    OVERLAPPED* overlapped;
    BOOL done = FALSE;
    DWORD error = 0;
};

BOOL WINAPI read_file(HANDLE file, uint8_t* buffer, DWORD len, DWORD* read, OVERLAPPED* overlapped) {
    // Opened before the read; the consumers of the bytes are told once they
    // are in, whether the read succeeded or failed (part may be written).
    gpu::kernel_write_begins(uintptr_t(buffer), len);
    Read r{file, buffer, len, read, overlapped};
    gpu::stall_wait(
        kStallReadFile, uintptr_t(file), len, 0,
        [](void* c) {
            Read& r = *static_cast<Read*>(c);
            // The kernel's write into a page that is not mapped fails the read
            // with no fault a handler could wait out: no change of mapping takes
            // a view under these bytes away meanwhile. A read that completes
            // later (overlapped) is not held.
            gpu::title_memory_reading(
                uintptr_t(r.buffer), r.len,
                [](void* c) {
                    Read& r = *static_cast<Read*>(c);
                    using F = BOOL(WINAPI*)(HANDLE, void*, DWORD, DWORD*, OVERLAPPED*);
                    static const F f = HOST("kernel32.dll", "ReadFile", F);
                    r.done = f(r.file, r.buffer, r.len, r.read, r.overlapped);
                    r.error = GetLastError();
                },
                &r);
            // An overlapped read still under way gets its bytes later, and
            // nothing here sees it end: its consumers are told now. The
            // title's callers read synchronously, so any such read says that
            // premise is wrong (said with their count, at each power of two).
            if (!r.done && r.error == ERROR_IO_PENDING) {
                static std::atomic<uint64_t> pending{0};
                const uint64_t n = pending.fetch_add(1, std::memory_order_relaxed) + 1;
                if ((n & (n - 1)) == 0)
                    log(Level::Warn, kTarget,
                        "ReadFile: an overlapped read into title memory completes later; its consumers are told "
                        "before its bytes are in n=" +
                            std::to_string(n) + " len=" + std::to_string(r.len) + " buffer=" + hex(uintptr_t(r.buffer)));
            }
        },
        &r);
    if (!r.done) gpu::read_failed(r.error);
    vicious_gpu_watch_kernel_wrote(uintptr_t(buffer), len);
    // The title reads the read's own error, not one of the telling's.
    SetLastError(r.error);
    return r.done;
}

// The host CRT reads large requests straight into the caller's buffer through
// the kernel, whose write fails on a guarded block instead of faulting into
// the guard. So the bytes are read beside, a chunk at a time (a caller may
// ask for far more than the file holds), and copied in from user mode, where
// a guarded block faults into the guard like the title's own writes. Returns
// the items read, as the CRT does; a partial last item's bytes are copied
// too, as the CRT leaves them.
size_t __cdecl fread_beside(uint8_t* buffer, size_t size, size_t count, File stream) {
    using F = size_t(__cdecl*)(void*, size_t, size_t, File);
    static const F f = HOST("ucrtbase.dll", "fread", F);
    const size_t total = (count != 0 && size > SIZE_MAX / count) ? SIZE_MAX : size * count;
    if (!buffer || total == 0) return f(buffer, size, count, stream);
    constexpr size_t kChunk = size_t(1) << 20;
    std::vector<uint8_t> beside(std::min(total, kChunk));
    size_t done = 0;
    while (done < total) {
        const size_t want = std::min(total - done, kChunk);
        const size_t n = f(beside.data(), 1, want, stream);
        if (n > 0) {
            gpu::kernel_write_begins(uintptr_t(buffer) + done, n);
            std::memcpy(buffer + done, beside.data(), n);
            vicious_gpu_watch_kernel_wrote(uintptr_t(buffer) + done, n);
            done += n;
        }
        if (n < want) break;
    }
    return done / size;
}

// _open(path, flags[, mode]) is variadic; on x64 the optional integer travels
// in the same register either way, so it is passed on as is.

// ---- the C++ library: std::basic_filebuf::open goes through _Fiopen ----

constexpr char kFiopen[] = "?_Fiopen@std@@YAPEAU_iobuf@@PEBDHH@Z";
constexpr char kFiopenWide[] = "?_Fiopen@std@@YAPEAU_iobuf@@PEB_WHH@Z";

// The stream's out, app and trunc bits.
constexpr int kStreamWrites = 2 | 8 | 16;

File __cdecl fiopen_wide(const wchar_t* path, int mode, int protection) {
    if ((mode & kStreamWrites) != 0 && crt_refused(path, "a file stream's open")) return nullptr;
    using F = File(__cdecl*)(const wchar_t*, int, int);
    static const F f = HOST("msvcp140.dll", kFiopenWide, F);
    const Wide p = wide(path);
    return f(p.ptr(), mode, protection);
}

File __cdecl fiopen(const char* path, int mode, int protection) {
    if ((mode & kStreamWrites) != 0 && crt_refused(path, "a file stream's open")) return nullptr;
    if (const auto p = narrow_path(path)) {
        using F = File(__cdecl*)(const wchar_t*, int, int);
        static const F f = HOST("msvcp140.dll", kFiopenWide, F);
        return f(p->c_str(), mode, protection);
    }
    using F = File(__cdecl*)(const char*, int, int);
    static const F f = HOST("msvcp140.dll", kFiopen, F);
    return f(path, mode, protection);
}

}  // namespace

std::optional<wchar_t> mount(const std::wstring& root) {
    const std::wstring w = root_wide(root);
    std::lock_guard guard(g_drives_lock);
    for (const auto& [letter, r] : g_drives)
        if (r == w) return letter;
    const DWORD used = GetLogicalDrives();
    for (wchar_t l = L'Z'; l >= L'D'; --l) {
        if ((used >> (l - L'A')) & 1) continue;
        bool taken = false;
        for (const auto& [m, _] : g_drives) taken = taken || m == l;
        if (taken) continue;
        if (enabled(Level::Debug, kTarget))
            log(Level::Debug, kTarget, "virtual drive: mounted drive=" + utf8(std::wstring(1, l)) + " root=" + utf8(root));
        g_drives.emplace_back(l, w);
        return l;
    }
    return std::nullopt;
}

void mount_at(wchar_t letter, const std::wstring& root) {
    if (letter >= L'a' && letter <= L'z') letter = wchar_t(letter - L'a' + L'A');
    if (letter < L'A' || letter > L'Z') return;
    const bool hides = (GetLogicalDrives() >> (letter - L'A')) & 1;
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget,
            "virtual drive: mounted drive=" + utf8(std::wstring(1, letter)) + " root=" + utf8(root) +
                " hides_host_drive=" + (hides ? "true" : "false"));
    const std::wstring w = root_wide(root);
    std::lock_guard guard(g_drives_lock);
    std::erase_if(g_drives, [&](const auto& d) { return d.first == letter; });
    g_drives.emplace_back(letter, w);
}

std::optional<std::wstring> translate(std::wstring_view path) {
    std::wstring_view prefix, rest = path;
    if (path.rfind(kVerbatim, 0) == 0) {
        prefix = kVerbatim;
        rest = path.substr(kVerbatim.size());
    }
    if (rest.size() < 2 || rest[1] != L':') return std::nullopt;
    wchar_t letter = rest[0];
    if (letter >= L'a' && letter <= L'z') letter = wchar_t(letter - L'a' + L'A');
    if (letter < L'A' || letter > L'Z') return std::nullopt;
    std::lock_guard guard(g_drives_lock);
    const auto it = std::find_if(g_drives.begin(), g_drives.end(), [&](const auto& d) { return d.first == letter; });
    if (it == g_drives.end()) return std::nullopt;
    const std::wstring& root = it->second;
    const std::wstring_view tail = rest.substr(2);
    if (prefix.empty() && root.size() + tail.size() >= kLong) {
        std::wstring out = verbatim(root, tail);
        out.push_back(L'\0');
        return out;
    }
    std::wstring out(prefix);
    out += root;
    // X: and X:name are relative to the root.
    if (tail.empty() || !separator(tail[0])) out += L'\\';
    const bool is_verbatim = !prefix.empty();
    for (const wchar_t c : tail) out += is_verbatim && c == L'/' ? L'\\' : c;
    out.push_back(L'\0');
    return out;
}

const Module& module() {
    static const Module m{
        "files",
        {"kernel32.dll", "kernelbase.dll", "api-ms-win-core-file-*", "api-ms-win-core-processenvironment-*",
         "ucrtbase.dll", "api-ms-win-crt-stdio-*", "api-ms-win-crt-filesystem-*", "api-ms-win-crt-time-*",
         "msvcp140.dll"},
        {
            exported("ReadFile", ct::timed<&read_file, ct::Group::Files>),
            exported("fread", ct::timed<&fread_beside, ct::Group::Files>),
            exported("CreateFileW", ct::timed<&create_file_w, ct::Group::Files>),
            exported("CreateFileA", ct::timed<&create_file_a, ct::Group::Files>),
            exported("CreateFile2", ct::timed<&create_file2, ct::Group::Files>),
            exported("DeleteFileA", narrow_change<kDeleteFileA, kDeleteFileW>),
            exported("DeleteFileW", wide_change<kDeleteFileW>),
            exported("RemoveDirectoryW", wide_change<kRemoveDirectoryW>),
            exported("SetFileAttributesW", wide_change<kSetFileAttributesW, DWORD>),
            exported("GetFileAttributesA", narrow_call<DWORD, kGetFileAttributesA, kGetFileAttributesW>),
            exported("CreateDirectoryW", create_directory_w),
            exported("GetFileAttributesW", wide_call<DWORD, kGetFileAttributesW>),
            exported("GetFileAttributesExW", wide_call<BOOL, kGetFileAttributesExW, int, void*>),
            exported("GetDiskFreeSpaceExW", wide_call<BOOL, kGetDiskFreeSpaceExW, uint64_t*, uint64_t*, uint64_t*>),
            exported("GetDiskFreeSpaceW", get_disk_free_space_w),
            exported("FindFirstFileW", wide_call<HANDLE, kFindFirstFileW, void*>),
            exported("FindFirstFileExW", wide_call<HANDLE, kFindFirstFileExW, int, void*, int, void*, DWORD>),
            exported("MoveFileExW", move_file_ex_w),
            exported("SetCurrentDirectoryA", narrow_call<BOOL, kSetCurrentDirectoryA, kSetCurrentDirectoryW>),
            exported("_wfopen", ct::timed<&wfopen, ct::Group::Files>),
            exported("_wfopen_s", ct::timed<&wfopen_s, ct::Group::Files>),
            exported("_wfsopen", ct::timed<&wfsopen, ct::Group::Files>),
            exported("fopen", ct::timed<&fopen_narrow, ct::Group::Files>),
            exported("fopen_s", ct::timed<&fopen_s_narrow, ct::Group::Files>),
            exported("_open", ct::timed<&crt_narrow<int, kOpen, kWopen, int, int>, ct::Group::Files>),
            exported("_wopen", ct::timed<&crt_wide<int, kWopen, int, int>, ct::Group::Files>),
            exported("_wstat64", crt_wide<int, kWstat64, void*>),
            exported("_stat64i32", crt_narrow<int, kStat64i32, kWstat64i32, void*>),
            exported("remove", remove_narrow),
            exported("_wchmod", crt_wide<int, kWchmod, int>),
            exported("_wutime64", crt_wide<int, kWutime64, void*>),
            exported(kFiopen, ct::timed<&fiopen, ct::Group::Files>),
            exported(kFiopenWide, ct::timed<&fiopen_wide, ct::Group::Files>),
        },
    };
    return m;
}

}  // namespace vicious::hle::files

using namespace vicious::hle;

extern "C" {

void vicious_hle_files_mount_at(uint16_t letter, const uint16_t* root, size_t len) {
    files::mount_at(wchar_t(letter), std::wstring(reinterpret_cast<const wchar_t*>(root), len));
}

}  // extern "C"
