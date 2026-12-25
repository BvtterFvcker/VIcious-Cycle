// Crash reports (cpp/loader/crash.cpp) under the locks a crash can leave
// held. Each case runs in a process of its own, which must end by itself in
// time with its whole report on stderr and in its crash log.
//
// test_crash                 every case
// test_crash <case> <log>    one of them, which crashes
#include <windows.h>
#include <winternl.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "bridge/loader.h"
#include "core/log.h"

namespace {

constexpr DWORD kEnded = 86;
constexpr const char* kSaid = "the title's last words";
constexpr const char* kLast = "the last line before the crash";
constexpr const char* kModule = "a module's line";

// The process as the runtime leaves it: the filter reports, and the process
// ends without Windows' own error window.
LONG WINAPI ends(EXCEPTION_POINTERS* info) {
    vicious_loader_report_unhandled(info);
    TerminateProcess(GetCurrentProcess(), kEnded);
    return EXCEPTION_CONTINUE_SEARCH;
}

std::atomic<bool> held{false};

// A thread that takes something and never gives it back.
template <class F>
void hold(F take) {
    std::thread([take] {
        take();
        held = true;
        Sleep(INFINITE);
    }).detach();
    while (!held) Sleep(1);
}

__declspec(noinline) void read_nothing() { *reinterpret_cast<volatile int*>(uintptr_t(0x10)) = 1; }

// Faults the thread's own handler takes (`times`; more on a second thread).
void one_fault_taken() {
    __try {
        read_nothing();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
void faults_taken(int times) {
    for (int i = 0; i < times; ++i) one_fault_taken();
    std::thread([] {
        for (;;) one_fault_taken();
    }).detach();
}

#pragma warning(push)
#pragma warning(disable : 4717)  // recursive on all paths: the point
__declspec(noinline) int deeper(volatile char* above) {
    volatile char here[256];
    here[0] = above[0];
    return deeper(here) + here[0];
}
#pragma warning(pop)

int crash(const std::string& which, const wchar_t* log) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    vicious_loader_report_crashes(0);
    // (brings the thread notices, which keep each thread's stack for the
    // report, into this exe)
    (void)vicious_loader_disable_thread_calls(0);
    SetUnhandledExceptionFilter(ends);
    if (!vicious_loader_crash_log_to(reinterpret_cast<const uint16_t*>(log), wcslen(log))) return 3;
    vicious_loader_note_title_output(kSaid, strlen(kSaid));
    if (which == "module") {
        // A module whose lines need a lock that is held.
        static std::mutex lock;
        hold([] { lock.lock(); });
        vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
            line(report, kModule, strlen(kModule));
            std::lock_guard<std::mutex> wait(lock);
            line(report, "never", 5);
        });
    } else {
        vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
            line(report, kModule, strlen(kModule));
        });
    }
    vicious::core::log_line(vicious::core::Area::Loader, 3, "test", kLast);
    if (which == "heap") {
        hold([] { HeapLock(GetProcessHeap()); });
    } else if (which == "streams") {
        hold([] {
            _lock_file(stderr);
            _lock_file(stdout);
        });
    } else if (which == "loader") {
        hold([] {
            const auto lock = reinterpret_cast<LONG(NTAPI*)(ULONG, ULONG*, ULONG_PTR*)>(
                reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrLockLoaderLock")));
            ULONG_PTR cookie = 0;
            if (!lock || lock(0, nullptr, &cookie) != 0) ExitProcess(4);
        });
    } else if (which == "two") {
        // A second thread faults all the while, each time taken by itself.
        hold([] { faults_taken(1); });
    }
    if (which == "stack") {
        std::thread([] {
            volatile char top = 1;
            deeper(&top);
        }).join();
    } else if (which == "thrown") {
        throw std::runtime_error("the reason");
    }
    read_nothing();
    return 0;
}

struct Case {
    const char* name;
    const char* head;
    // The modules' lines as they must stand on stderr (both reports, the
    // first-chance one first) and in the log (the second one alone).
    const char* said;
    const char* kept;
};

const Case kCases[] = {
    {"plain", "0xc0000005", kModule, kModule},
    {"heap", "0xc0000005", kModule, kModule},
    {"streams", "0xc0000005", kModule, kModule},
    {"loader", "0xc0000005", kModule, kModule},
    {"module", "0xc0000005", "did not all come in 5 s", "they are held up"},
    {"two", "0xc0000005", kModule, kModule},
    {"stack", "0xc00000fd", kModule, kModule},
    {"thrown", "0xe06d7363", kModule, kModule},
};

std::string text_of(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

// One case in a process of its own: what went wrong, or nothing.
std::string run(const Case& c, const std::wstring& exe, const std::filesystem::path& folder) {
    const std::wstring name(c.name, c.name + strlen(c.name));
    const auto log = folder / (name + L".log"), err = folder / (name + L".err");
    std::filesystem::remove(log);
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    const HANDLE out = CreateFileW(err.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, nullptr);
    STARTUPINFOW start{};
    start.cb = sizeof start;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdError = start.hStdOutput = out;
    std::wstring line = L"\"" + exe + L"\" " + name + L" \"" + log.wstring() + L"\"";
    PROCESS_INFORMATION process{};
    const BOOL made = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
                                     &start, &process);
    CloseHandle(out);
    if (!made) return "not started";
    // (the module case waits 5 s)
    const bool ended = WaitForSingleObject(process.hProcess, 25000) == WAIT_OBJECT_0;
    if (!ended) TerminateProcess(process.hProcess, 1);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    const std::string kept = text_of(log), said = text_of(err);
    std::string bad;
    if (!ended) bad += " hung;";
    if (ended && code != kEnded) bad += " ended with " + std::to_string(code) + ";";
    if (!has(kept, "unix time ")) bad += " no head in the log;";
    for (const std::string* text : {&kept, &said}) {
        const char* const where = text == &kept ? "the log" : "stderr";
        const auto want = [&](const char* part) {
            if (!has(*text, part)) bad += std::string(" ") + where + " lacks \"" + part + "\";";
        };
        want("vicious: unhandled exception ");
        want(c.head);
        want("  rax 0x");
        want("  #0  ");
        want("  #3  ");
        want("test_crash.exe+0x");
        want(text == &kept ? c.kept : c.said);
        want("  title said: the title's last words");
    }
    if (!has(said, kLast)) bad += " the log's last line is lost;";
    if (std::string(c.name) == "stack" && !has(kept, "the thread's stack ran out")) bad += " not named a stack overflow;";
    if (std::string(c.name) == "thrown" && !has(kept, "runtime_error@std@@: the reason thrown")) bad += " the reason is lost;";
    // Both reports whole, one after the other.
    if (std::string(c.name) == "two") {
        size_t at = 0, heads = 0;
        for (; (at = said.find("vicious: ", at)) != std::string::npos; ++at) {
            ++heads;
            const size_t next = said.find("vicious: ", at + 1), words = said.find("a module's line", at);
            if (next != std::string::npos && (words == std::string::npos || words > next)) bad += " two reports mixed;";
        }
        if (heads < 3) bad += " fewer than three reports;";
    }
    return bad;
}

int all() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto folder = std::filesystem::temp_directory_path() / ("vicious-test-crash-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    std::vector<std::string> bad(std::size(kCases));
    std::vector<std::thread> threads;
    for (size_t i = 0; i < std::size(kCases); ++i) threads.emplace_back([&, i] { bad[i] = run(kCases[i], exe, folder); });
    for (std::thread& t : threads) t.join();
    int failures = 0;
    for (size_t i = 0; i < std::size(kCases); ++i) {
        std::printf("%s %s%s\n", bad[i].empty() ? "ok  " : "FAIL", kCases[i].name, bad[i].c_str());
        failures += !bad[i].empty();
    }
    std::printf("%zu cases, %d failures\n", std::size(kCases), failures);
    if (failures == 0) {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    } else {
        std::printf("kept: %s\n", folder.string().c_str());
    }
    return failures ? 1 : 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return all();
    std::string name;
    for (const wchar_t* c = argv[1]; *c; ++c) name += char(*c);
    return crash(name, argv[2]);
}
