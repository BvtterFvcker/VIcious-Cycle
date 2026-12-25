// The title's thread-locals at the start of our own static TLS block
// (cpp\bridge\loader.h).
//
// Every thread has an array with one pointer for each TLS index, to that
// module's block of thread-locals. An exe always has index 0, so the title's
// code reads its block as `mov r, gs:[0x58]; mov r, [r]`: entry 0, whatever
// module that is. Here it is our exe's, the title being mapped as a DLL. So
// the first kRoom bytes of our block are left empty for it: no thread-local
// of ours lies there, and what the title's code finds through entry 0 is its
// own, at the offsets it was built with. Its code runs as it is, with no
// load changed.
//
// Windows copies a new thread's block from our image's TLS data, so the
// title's initial values are written there once (the linker puts that data
// with the constants, on read-only pages); the threads that run by then get
// them written into their blocks.
//
// The room is made by this file taking the place of the C runtime's
// tlssup.obj: `_tls_start` is where the block begins, and the compiler's
// thread-locals (section .tls$) follow whatever is in section .tls.
#include <windows.h>
#include <tlhelp32.h>

#include <atomic>
#include <cstdint>
#include <cstring>

#include "bridge/loader.h"

#pragma section(".tls", long, read, write)
#pragma section(".tls$ZZZ", long, read, write)
#pragma section(".CRT$XLA", long, read)
#pragma section(".CRT$XLZ", long, read)
#pragma section(".rdata$T", long, read)

namespace {

// The title's block is 0x1480 bytes.
constexpr size_t kRoom = 0x2000;
constexpr size_t kAlign = 64;

}  // namespace

extern "C" {

// This exe's TLS index.
ULONG _tls_index = 0;
// The block's first and last bytes, as every thread gets them.
__declspec(allocate(".tls")) alignas(kAlign) char _tls_start[kRoom] = {};
__declspec(allocate(".tls$ZZZ")) char _tls_end = 0;
// Windows calls each pointer after the first of these, up to the null one.
__declspec(allocate(".CRT$XLA")) PIMAGE_TLS_CALLBACK __xl_a = nullptr;
__declspec(allocate(".CRT$XLZ")) PIMAGE_TLS_CALLBACK __xl_z = nullptr;
// The directory the linker puts in the exe's header, by this name.
__declspec(allocate(".rdata$T")) extern const IMAGE_TLS_DIRECTORY64 _tls_used = {
    reinterpret_cast<ULONGLONG>(_tls_start), reinterpret_cast<ULONGLONG>(&_tls_end),
    reinterpret_cast<ULONGLONG>(&_tls_index), reinterpret_cast<ULONGLONG>(&__xl_a + 1), 0, 0};

}  // extern "C"

namespace {

// The bytes of the room the title has (0: it is not in use).
std::atomic<size_t> used{0};

// THREAD_BASIC_INFORMATION (ntddk).
struct BasicInfo {
    LONG exit_status;
    const uintptr_t* teb;
    uintptr_t client_id[2];
    uintptr_t affinity;
    LONG priority, base_priority;
};
using QueryThread = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);

// What new threads start with, in the room: `len` bytes of `raw`, zeros
// behind them.
bool write_template(const void* raw, size_t len) {
    DWORD old = 0;
    if (!VirtualProtect(_tls_start, kRoom, PAGE_READWRITE, &old)) return false;
    std::memcpy(_tls_start, raw, len);
    std::memset(_tls_start + len, 0, kRoom - len);
    DWORD ignored = 0;
    VirtualProtect(_tls_start, kRoom, old, &ignored);
    return true;
}

// Our block of the thread whose TEB is `teb`: entry 0 of its TLS array
// (+0x58), or null while (or for good) it has none.
char* block_of(const uintptr_t* teb) {
    const uintptr_t array = teb[0x58 / 8];
    return array ? *reinterpret_cast<char* const*>(array) : nullptr;
}

// Writes the title's initial values into the block of another thread,
// stopped meanwhile. Nothing here takes a lock or memory: the thread may
// hold either.
bool give(HANDLE thread, QueryThread query, size_t size) {
    if (SuspendThread(thread) == DWORD(-1)) return false;
    // It is stopped only once its context can be read.
    CONTEXT context;
    context.ContextFlags = CONTEXT_CONTROL;
    BasicInfo info{};
    bool given = false;
    if (GetThreadContext(thread, &context) && query(thread, 0, &info, sizeof info, nullptr) == 0 && info.teb)
        if (char* block = block_of(info.teb)) {
            std::memcpy(block, _tls_start, size);
            given = true;
        }
    ResumeThread(thread);
    return given;
}

}  // namespace

extern "C" size_t vicious_loader_tls_room(void) { return kRoom; }

extern "C" void vicious_loader_tls_home_thread(void) {
    const size_t size = used.load(std::memory_order_seq_cst);
    if (size) std::memcpy(block_of(reinterpret_cast<const uintptr_t*>(NtCurrentTeb())), _tls_start, size);
}

extern "C" int32_t vicious_loader_tls_home(const void* raw, size_t raw_len, size_t zero, size_t align, size_t* threads,
                                           const char** why) {
    *threads = 0;
    const size_t size = raw_len + zero;
    if (_tls_index != 0) return *why = "our own TLS index is not 0", 0;
    if (used.load(std::memory_order_relaxed) != 0) return *why = "the room is taken", 0;
    if (size == 0 || raw_len > kRoom || size > kRoom) return *why = "its block does not fit the room", 0;
    if (align > kAlign || reinterpret_cast<uintptr_t>(block_of(reinterpret_cast<const uintptr_t*>(NtCurrentTeb()))) % kAlign)
        return *why = "its block's alignment", 0;
    const auto query = reinterpret_cast<QueryThread>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
    if (!query) return *why = "no NtQueryInformationThread", 0;
    if (!write_template(raw, raw_len)) return *why = "our TLS data cannot be written", 0;
    // From here on a starting thread takes the values itself
    // (vicious_loader_tls_home_thread). One that was past that point has its
    // block by now, so the list below has it.
    used.store(size, std::memory_order_seq_cst);
    vicious_loader_tls_home_thread();
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        used.store(0, std::memory_order_seq_cst);
        write_template(raw, 0);
        return *why = "the threads that run could not be listed", 0;
    }
    const DWORD process = GetCurrentProcessId(), me = GetCurrentThreadId();
    THREADENTRY32 entry{};
    entry.dwSize = sizeof entry;
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != process || entry.th32ThreadID == me) continue;
        const HANDLE thread =
            OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID);
        if (!thread) continue;
        *threads += give(thread, query, size);
        CloseHandle(thread);
    }
    CloseHandle(snapshot);
    return 1;
}
