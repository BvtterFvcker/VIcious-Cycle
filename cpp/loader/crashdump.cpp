// A memory dump beside the crash log, for a debugger to open: every thread's
// stack, the memory their registers and stacks point at, the modules' data (the
// title's globals among it) and the layout of the address space; about 250 MB.
//
// The thread that writes it is made when the crash log is, and sleeps until a
// crash: then nothing is started, loaded or asked of the heap by the thread
// that faulted, which waits WAIT_MS at most and goes on either way. One dump a
// run, under a name of its own only once it is whole; the newest KEPT stay.
//
// VICIOUS_CRASH_DUMP=1 or 0: on in a diagnostics build, off in a player's (it
// takes disk space, and holds paths with the player's name in them).
#include <windows.h>

#include <dbghelp.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

#include "loader/crash.h"

namespace vicious::loader {
namespace {

constexpr DWORD WAIT_MS = 120'000;
constexpr size_t KEPT = 2;
constexpr size_t PATH_MOST = 1024;

using WriteDump = decltype(&MiniDumpWriteDump);

struct Dump {
    WriteDump write = nullptr;
    HANDLE ask = nullptr, done = nullptr;
    wchar_t part[PATH_MOST]{}, whole[PATH_MOST]{};
    MINIDUMP_EXCEPTION_INFORMATION of{};
    std::atomic<bool> there{false}, taken{false}, good{false};
};
Dump dump;

bool wanted() {
    char v[8]{};
    const DWORD n = GetEnvironmentVariableA("VICIOUS_CRASH_DUMP", v, sizeof v);
#ifdef VICIOUS_DIAGNOSTICS
    return !(n == 1 && v[0] == '0');
#else
    return n == 1 && v[0] == '1';
#endif
}

DWORD WINAPI dump_thread(void*) {
    SetEvent(dump.done);
    WaitForSingleObject(dump.ask, INFINITE);
    const HANDLE file = CreateFileW(dump.part, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        const auto kind = MINIDUMP_TYPE(MiniDumpWithDataSegs | MiniDumpWithIndirectlyReferencedMemory |
                                        MiniDumpWithFullMemoryInfo | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
        const BOOL wrote = dump.write(GetCurrentProcess(), GetCurrentProcessId(), file, kind, &dump.of, nullptr, nullptr);
        CloseHandle(file);
        if (wrote && MoveFileExW(dump.part, dump.whole, MOVEFILE_REPLACE_EXISTING))
            dump.good.store(true, std::memory_order_release);
        else
            DeleteFileW(dump.part);
    }
    SetEvent(dump.done);
    return 0;
}

}  // namespace

void crash_dump_ready(const std::wstring& crash_log) {
    namespace fs = std::filesystem;
    if (!wanted() || dump.write) return;
    const HMODULE library = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto write = library ? reinterpret_cast<WriteDump>(GetProcAddress(library, "MiniDumpWriteDump")) : nullptr;
    if (!write) return;
    const fs::path folder = fs::path(crash_log).parent_path();
    std::error_code failed;
    std::vector<fs::path> before;
    for (const auto& e : fs::directory_iterator(folder, failed)) {
        const std::wstring name = e.path().filename().wstring();
        if (name.starts_with(L"crash-") && name.ends_with(L".dmp")) before.push_back(e.path());
    }
    // (the names begin with the time, so the oldest stand first)
    std::sort(before.begin(), before.end());
    for (size_t i = 0; i + KEPT <= before.size(); i++) fs::remove(before[i], failed);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t name[64];
    swprintf_s(name, L"crash-%04u%02u%02u-%02u%02u%02u.dmp", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
               now.wSecond);
    const std::wstring whole = (folder / name).wstring(), part = whole + L".part";
    if (part.size() >= PATH_MOST) return;
    std::copy(whole.begin(), whole.end(), dump.whole);
    std::copy(part.begin(), part.end(), dump.part);
    dump.ask = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    dump.done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!dump.ask || !dump.done) return;
    dump.write = write;
    const HANDLE thread = CreateThread(nullptr, 1 << 20, dump_thread, nullptr, 0, nullptr);
    if (!thread) return;
    SetThreadDescription(thread, L"vicious-crash-dump");
    CloseHandle(thread);
    // (past its first step, which takes the Windows loader's lock)
    if (WaitForSingleObject(dump.done, 1000) == WAIT_OBJECT_0) dump.there.store(true, std::memory_order_release);
}

const char* crash_dump(const EXCEPTION_POINTERS* info) {
    if (!dump.there.load(std::memory_order_acquire)) return nullptr;
    if (dump.taken.exchange(true, std::memory_order_acq_rel)) return "  (a memory dump is written for the first crash only)";
    dump.of.ThreadId = GetCurrentThreadId();
    dump.of.ExceptionPointers = const_cast<EXCEPTION_POINTERS*>(info);
    dump.of.ClientPointers = FALSE;
    SetEvent(dump.ask);
    if (WaitForSingleObject(dump.done, WAIT_MS) != WAIT_OBJECT_0) return "  (the memory dump was not over in 2 minutes)";
    return dump.good.load(std::memory_order_acquire) ? "  memory dump written beside this file (crash-*.dmp)"
                                                     : "  (no memory dump: it could not be written)";
}

}  // namespace vicious::loader
