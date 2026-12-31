// Crash reports (cpp/loader/crash.cpp) under the locks a crash can leave
// held. Each case runs in a process of its own, which must end by itself in
// time with its whole report on stderr and in its crash log.
//
// test_crash                 every case
// test_crash <case> <log>    one of them, which crashes
#include <windows.h>

#include <atomic>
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
#include "loader/waysout.h"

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
    vicious::core::log_line(vicious::core::Area::Loader, 2, "test", kLast);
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

// Teller of straw: seat, book, basket and heap laid by our own hand, and his way out of each stumble squinted at.
namespace ways = vicious::loader::waysout;
struct Straw {
    static constexpr uint64_t CAVE = 0x3DF'0000, WORDS = 0x3DE'7AD9, DOOR = 0x3DE'7D62;
    std::vector<uint64_t> seat = std::vector<uint64_t>(0x700 / 8), who = std::vector<uint64_t>(0x200 / 8),
                          pages = std::vector<uint64_t>(8 * 7), before = std::vector<uint64_t>(32), hands = std::vector<uint64_t>(32, 7);
    uint8_t* cave = static_cast<uint8_t*>(VirtualAlloc(nullptr, CAVE, MEM_RESERVE, PAGE_READWRITE));
    CONTEXT c{};
    static uint64_t of(const std::vector<uint64_t>& v, size_t i = 0) { return reinterpret_cast<uint64_t>(v.data() + i); }
    uint64_t base() const { return reinterpret_cast<uint64_t>(cave); }
    Straw() {
        VirtualAlloc(cave + 0x3DE'7000, 0x1000, MEM_COMMIT, PAGE_READWRITE);
        const uint8_t words[] = {0x49, 0x89, 0x45, 0x00, 0x48, 0x8B, 0x42, 0x20, 0x48, 0x89, 0x45, 0x70}, door[] = {0xC6, 0x45, 0x10, 0x02, 0xC5, 0xF8, 0x77};
        std::memcpy(cave + WORDS, words, sizeof words);
        std::memcpy(cave + DOOR, door, sizeof door);
        const auto put = [](std::vector<uint64_t>& v, size_t at, uint64_t value) { v[at / 8] = value; };
        put(seat, 0x58, of(who)), put(seat, 0x70, of(who) + 0x90);
        put(seat, 0x518, base() + 0x3DE'2054), put(seat, 0x588, base() + 0x5'188F);
        put(seat, 0x5B0, 0x1'0000), put(seat, 0x5B8, 2);
        put(who, 0x10, 1);
        put(who, 0x40, of(pages)), put(who, 0x48, of(pages, 21)), put(who, 0x50, of(pages, 7)), put(who, 0x58, of(pages, 56));
        put(who, 0x68, of(before)), put(who, 0x78, of(before, 32));
        put(who, 0x80, of(hands)), put(who, 0x88, of(hands, 32)), put(who, 0x90, of(hands, 6));
        pages[7 + 2] = of(hands, 4), pages[7 + 4] = of(before, 4);
        c.Rsp = of(seat);
    }
    ~Straw() { VirtualFree(cave, 0, MEM_RELEASE); }
};
int teller() {
    int failures = 0;
    const auto holds = [&](bool yes, const char* what) {
        if (!yes) std::printf("FAIL teller: %s\n", what), failures++;
    };
    {
        Straw s;
        holds(ways::story_cut(s.c, s.base()), "a story somebody asked for ends");
        holds(s.c.Rip == s.base() + Straw::WORDS && s.c.Rax == Straw::of(s.hands, 6) && s.c.Rdx == Straw::of(s.pages, 7) &&
                  s.c.Rbp == Straw::of(s.who) && s.c.R13 == Straw::of(s.who) + 0x90,
              "it ends behind its two answers");
        holds(s.hands[3] == 7 && s.hands[4] == 0 && s.hands[5] == 0 && s.hands[6] == 7 && s.who[2] == 1, "both answers are empty, nothing else is touched");
    }
    {
        Straw s;
        s.who[0x48 / 8] += 8;
        holds(ways::story_cut(s.c, s.base()) && s.c.Rip == s.base() + Straw::DOOR + 4 && uint8_t(s.who[2]) == 2 && s.hands[4] == 7,
              "a book with a crooked page: only the door");
    }
    {
        Straw s;
        s.seat[0x588 / 8]++;
        holds(!ways::story_cut(s.c, s.base()) && s.who[2] == 1, "his own story is not cut");
    }
    {
        Straw s;
        s.hands[6] = 0, s.c.Rbx = 64;
        s.seat[0x30 / 8] = 0x0C10;
        holds(!ways::heap_of_air(s.c, 0x3DE'6491, 0x18), "another carrier's word");
        holds(!ways::heap_of_air(s.c, 0x3DE'4E50, 0x24), "a stumble behind the heap");
        holds(ways::heap_of_air(s.c, 0x3DE'4E50, 0x18) && s.hands[6] == 0 && uint32_t(s.hands[7]) == 0 && s.hands[8] == 7, "a heap of twelve");
        s.hands[6] = Straw::of(s.before);
        holds(!ways::heap_of_air(s.c, 0x3DE'4E50, 0x18), "a man who is there");
        s.hands[5] = 0x20, s.c.Rbx = 243, s.seat[0x30 / 8] = 0x10;
        holds(ways::heap_of_air(s.c, 0x3DE'5BF0, 0x2F) && s.hands[5] == 0 && s.hands[6] == 0 && s.c.Rdi == 0x10, "a heap over its own path");
        s.who[0x90 / 8] = Straw::of(s.hands, 31), s.hands[30] = 0;
        holds(!ways::heap_of_air(s.c, 0x3DE'5BF0, 0x8) || s.hands[31] == 0, "a heap that still fits");
        s.seat[0x30 / 8] = 0x18, s.hands[30] = 0;
        holds(!ways::heap_of_air(s.c, 0x3DE'5BF0, 0x8), "a heap with no room");
    }
    {
        CONTEXT c{};
        uint64_t kind = 0, address = UINT64_MAX;
        c.Rdx = 0x14;
        holds(ways::crooked_scoop(0x3DE'2DFA, c, kind, address) && kind == 0 && address == 0x1C, "a crooked scoop out");
        c.Rcx = 0x24;
        holds(ways::crooked_scoop(0x3DE'3548, c, kind, address) && kind == 1 && address == 0x3C, "a crooked scoop in");
        c.Rcx = 0x28;
        holds(!ways::crooked_scoop(0x3DE'3548, c, kind, address) && !ways::crooked_scoop(0x3DE'3549, c, kind, address), "flat ground, another place");
    }
    {
        Straw s;
        s.hands[4] = 0, s.hands[5] = 9;
        s.c.R13 = Straw::of(s.who) + 0x90, s.c.Rax = Straw::of(s.hands, 6), s.c.Rcx = 9, s.c.R8 = 5;
        holds(ways::script_place_missing(s.c) && s.c.R8 == 0, "nowhere in no list");
        s.hands[4] = 1;
        holds(!ways::script_place_missing(s.c), "a list that is there");
    }
    {
        ways::Lungs l;
        bool good = true;
        for (uint64_t picture = 1; picture < 5'000; picture++)
            for (uint64_t i = 0; i < 40; i++) good = good && l.stumble(1, picture, picture * 8'333 + i * 20) == ways::Wind::GOOD;
        holds(good, "forty stumbles in each picture");
        ways::Lungs m;
        uint64_t n = 0;
        while (n < 200'000 && m.stumble(1, 0, 1 + n * 10) == ways::Wind::GOOD) n++;
        holds(n == 4'096, "round a tree");
        while (n < 200'000 && m.stumble(1, 0, 1 + n * 10) == ways::Wind::ROUND) n++;
        holds(n > 90'000 && n < 101'000, "no wind left");
        holds(m.stumble(2, 0, 90'000'000) == ways::Wind::GOOD && m.stumble(1, 0, 90'000'001) == ways::Wind::GOOD, "a minute of rest");
        ways::Lungs w;
        n = 0;
        while (n < 100 && w.stumble(1, 5, 1 + n * 110'000) == ways::Wind::GOOD) n++;
        holds(n == 10, "the same wall for a second");
        ways::Lungs x;
        n = 0;
        while (n < 10'000 && x.cut(1 + n * 1'000)) n++;
        holds(n == 2'000, "one story cut after another");
    }
    std::printf("teller: %d failures\n", failures);
    return failures ? 1 : 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return all() + teller();
    std::string name;
    for (const wchar_t* c = argv[1]; *c; ++c) name += char(*c);
    return crash(name, argv[2]);
}
