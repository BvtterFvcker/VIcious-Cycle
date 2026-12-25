// Where every thread is (cpp\bridge\loader.h): VICIOUS_STACKS=<seconds>
// [,<seconds>...] prints each thread's unwound stack as `module+rva` that
// many seconds after vicious_loader_dump_stacks_on_schedule, to find what a
// title waits on.
#include <windows.h>
#include <winternl.h>
#include <tlhelp32.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "bridge/loader.h"
#include "loader/crash.h"

namespace {

using namespace vicious::loader;

// THREAD_BASIC_INFORMATION (ntddk).
struct BasicInfo {
    LONG exit_status;
    const uintptr_t* teb;
    uintptr_t client_id[2];
    uintptr_t affinity;
    LONG priority;
    LONG base_priority;
};

using QueryThread = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
constexpr ULONG kThreadBasicInformation = 0;
constexpr ULONG kThreadQuerySetWin32StartAddress = 9;

QueryThread query_thread() {
    static const QueryThread query = reinterpret_cast<QueryThread>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
    return query;
}

// The thread's frames (into `frames`, room for kMaxFrames; how many) and
// its current and base scheduling priority (0-31).
size_t frames_of(HANDLE thread, uint64_t* frames, LONG& priority, LONG& base) {
    BasicInfo info{};
    priority = base = 0;
    if (query_thread()(thread, kThreadBasicInformation, &info, sizeof info, nullptr) != 0 || !info.teb) return 0;
    priority = info.priority;
    base = info.base_priority;
    // The TEB of a live thread of this process: its NT_TIB holds the stack
    // base at +8 and the stack limit at +0x10.
    const uintptr_t high = info.teb[1], low = info.teb[2];
    CONTEXT context{};
    context.ContextFlags = CONTEXT_FULL;
    // Nothing between suspend and resume allocates or takes a lock the
    // thread could hold besides the unwinder's own.
    if (SuspendThread(thread) == DWORD(-1)) return 0;
    size_t n = 0;
    if (GetThreadContext(thread, &context)) n = unwind_into(context, low, high, frames);
    ResumeThread(thread);
    return n;
}

uintptr_t start_of(HANDLE thread) {
    uintptr_t start = 0;
    query_thread()(thread, kThreadQuerySetWin32StartAddress, &start, sizeof start, nullptr);
    return start;
}

std::string name_of(HANDLE thread) {
    PWSTR name = nullptr;
    if (FAILED(GetThreadDescription(thread, &name)) || !name) return {};
    const int len = int(wcslen(name));
    std::string out;
    if (len > 0) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, name, len, nullptr, 0, nullptr, nullptr);
        out.resize(size_t(n));
        WideCharToMultiByte(CP_UTF8, 0, name, len, out.data(), n, nullptr, nullptr);
    }
    LocalFree(name);
    return out;
}

}  // namespace

// Every other thread's stack, to `out`. Each thread is suspended only
// while its context is read and unwound into a buffer allocated beforehand
// (it may hold the heap lock).
void vicious::loader::dump_stacks(void (*out)(std::string_view)) {
    const DWORD me = GetCurrentThreadId(), process = GetCurrentProcessId();
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return;
    std::vector<DWORD> ids;
    THREADENTRY32 entry{};
    entry.dwSize = sizeof entry;
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry))
        if (entry.th32OwnerProcessID == process && entry.th32ThreadID != me) ids.push_back(entry.th32ThreadID);
    CloseHandle(snapshot);
    out("vicious: stacks of " + std::to_string(ids.size()) + " threads\n");
    std::vector<uint64_t> frames(kMaxFrames);
    for (const DWORD id : ids) {
        const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, id);
        if (!thread) continue;
        LONG priority, base;
        const size_t n = frames_of(thread, frames.data(), priority, base);
        out("  thread " + std::to_string(id) + " \"" + name_of(thread) + "\" start " + locate(start_of(thread)) +
               " priority " + std::to_string(priority) + " (base " + std::to_string(base) + ")\n");
        for (size_t i = 0; i < n; i++) {
            char number[16];
            std::snprintf(number, sizeof number, "    #%-2zu ", i);
            out(number + locate(uintptr_t(frames[i])) + "\n");
        }
        CloseHandle(thread);
    }
}

extern "C" void vicious_loader_dump_stacks(void) { dump_stacks(&eprint); }

// Reads VICIOUS_STACKS and, if set, starts a thread that prints every
// thread's stack at each listed time (seconds from now).
extern "C" void vicious_loader_dump_stacks_on_schedule(void) {
    // The process environment as it is now (switches set after start-up
    // included), not the C runtime's copy of it.
    const DWORD need = GetEnvironmentVariableA("VICIOUS_STACKS", nullptr, 0);
    if (need == 0) return;
    std::string all(need, '\0');
    all.resize(GetEnvironmentVariableA("VICIOUS_STACKS", all.data(), need));
    std::vector<double> times;
    size_t from = 0;
    while (from <= all.size()) {
        size_t comma = all.find(',', from);
        if (comma == std::string::npos) comma = all.size();
        std::string t = all.substr(from, comma - from);
        const size_t first = t.find_first_not_of(" \t\r\n"), last = t.find_last_not_of(" \t\r\n");
        t = first == std::string::npos ? "" : t.substr(first, last - first + 1);
        char* end = nullptr;
        const double value = t.empty() ? 0 : std::strtod(t.c_str(), &end);
        if (!t.empty() && end == t.c_str() + t.size()) times.push_back(value);
        from = comma + 1;
    }
    // As a total order: NaN after every number (and slept as 0).
    std::sort(times.begin(), times.end(), [](double a, double b) { return std::isnan(b) ? !std::isnan(a) : a < b; });
    const auto start = std::chrono::steady_clock::now();
    std::thread([times, start] {
        for (const double t : times) {
            const auto at = start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                        std::chrono::duration<double>(std::isnan(t) || t < 0 ? 0 : t));
            std::this_thread::sleep_until(at);
            vicious_loader_dump_stacks();
        }
    }).detach();
}
