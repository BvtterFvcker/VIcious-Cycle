// Differential test of cpp/loader's hooks, detours and crash code against
// the recorded answers (cache\tests\loader\hooks.txt):
//
// test_hooks <hooks.txt>
//
//   W <15 bytes> <len>                       clwb's length (0: not clwb)
//   P <bytes|-> <found> <base> <limit> <len> a clwb write-back loop
//   F <a> <b> <flags>                        cmp's flags
//   C <5 bytes> <site> <target> <0|1>        whether the bytes are a call to target
//   B <before> <resume> <bytes|-> <code>     a hook thunk
//   A <after> <code>                         an after stub
//   D <target> <relay> <hook> <bytes> <rip offsets|-> <code> <jump>   a detour's code
//   M <kind> <text>                          what lies at an address of that kind
//   L <kind> <text>                          an address named
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "bridge/loader.h"

namespace {

int failures = 0, checked = 0;

void fail(const std::string& what) {
    if (++failures <= 20) std::printf("FAIL %s\n", what.c_str());
}

std::vector<uint8_t> unhex(const std::string& s) {
    std::vector<uint8_t> out;
    if (s == "-") return out;
    for (size_t i = 0; i + 1 < s.size(); i += 2) out.push_back(uint8_t(std::stoul(s.substr(i, 2), nullptr, 16)));
    return out;
}

std::string hex(const uint8_t* b, size_t n) {
    static const char digits[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) {
        s += digits[b[i] >> 4];
        s += digits[b[i] & 15];
    }
    return s;
}

uint64_t u64(const std::string& s) { return std::stoull(s, nullptr, 16); }

// The same generator as the fixture writer's.

std::string memory_at(uintptr_t at) {
    char out[512];
    return std::string(out, vicious_loader_memory_at(at, out, sizeof out));
}

std::string locate(uintptr_t at) {
    char out[512];
    return std::string(out, vicious_loader_locate(at, out, sizeof out));
}

uintptr_t address_of(const std::string& kind) {
    if (kind == "null") return 0;
    if (kind == "kernel") return 0xffff800000000000ull;
    if (kind == "bare") return 0x12345;
    if (kind == "sleep")
        return reinterpret_cast<uintptr_t>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "Sleep")));
    if (kind == "reserved") return reinterpret_cast<uintptr_t>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE, PAGE_READWRITE));
    DWORD protect = 0;
    if (kind == "guard") protect = PAGE_READWRITE | PAGE_GUARD;
    if (kind == "rw") protect = PAGE_READWRITE;
    if (kind == "ro") protect = PAGE_READONLY;
    if (kind == "none") protect = PAGE_NOACCESS;
    if (kind == "rwx") protect = PAGE_EXECUTE_READWRITE;
    return reinterpret_cast<uintptr_t>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, protect));
}

}  // namespace

// A call with a routine of ours after it, made on two fibers of one thread and
// finished on two threads, as the title's jobs do: each comes back to its own
// caller, with its own argument told to the routine.
struct Job {
    void* fiber = nullptr;   // the job's own
    void* runner = nullptr;  // where it goes back to
    uint64_t (*call)(Job*, uint64_t) = nullptr;
    uint64_t argument = 0, result = 0, told = 0;
    bool done = false;
};

uint64_t halting(Job* job, uint64_t argument) {
    SwitchToFiber(job->runner);  // comes back on whichever thread runs it next
    return argument * 3 + 1;
}

void told_after(uintptr_t first, uintptr_t cookie) {
    if (cookie == 7) reinterpret_cast<Job*>(first)->told++;
}

void WINAPI run_job(void* p) {
    auto* job = static_cast<Job*>(p);
    job->result = job->call(job, job->argument);
    job->done = true;
    for (;;) SwitchToFiber(job->runner);
}

void resume(Job& job) {
    job.runner = GetCurrentFiber();
    SwitchToFiber(job.fiber);
}

DWORD WINAPI other_thread(void* p) {
    ConvertThreadToFiber(nullptr);
    resume(*static_cast<Job*>(p));
    ConvertFiberToThread();
    return 0;
}

void check_after_on_fibers() {
    checked++;
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!page) return fail("after-call: no page");
    // sub rsp, 28h; call near; add rsp, 28h; ret ... near: jmp [halting]
    const uint8_t code[] = {0x48, 0x83, 0xec, 0x28, 0xe8, 0x17, 0, 0, 0, 0x48, 0x83, 0xc4, 0x28, 0xc3};
    const uint8_t go[] = {0xff, 0x25, 0, 0, 0, 0};
    std::memcpy(page, code, sizeof code);
    std::memcpy(page + 32, go, sizeof go);
    const uint64_t to = uint64_t(uintptr_t(&halting));
    std::memcpy(page + 32 + sizeof go, &to, 8);
    const uintptr_t site = uintptr_t(page) + 4;
    uint8_t old[5];
    std::memcpy(old, page + 4, 5);
    uintptr_t stub = 0, value = 0;
    if (vicious_loader_after_stub_c(site, old, told_after, 7, &stub) != 0 ||
        vicious_loader_call_site(site, old, stub, &value) != 0)
        return fail("after-call: not placed");
    ConvertThreadToFiber(nullptr);
    Job jobs[3];
    for (uint64_t i = 0; i < 3; i++) {
        jobs[i].call = reinterpret_cast<uint64_t (*)(Job*, uint64_t)>(page);
        jobs[i].argument = 100 + i;
        jobs[i].fiber = CreateFiber(0, run_job, &jobs[i]);
        resume(jobs[i]);
    }
    // The first two finish on other threads, the oldest first; the last here.
    for (int i = 0; i < 2; i++) {
        const HANDLE thread = CreateThread(nullptr, 0, other_thread, &jobs[i], 0, nullptr);
        if (!thread) return fail("after-call: no thread");
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    }
    resume(jobs[2]);
    for (uint64_t i = 0; i < 3; i++) {
        if (!jobs[i].done || jobs[i].result != (100 + i) * 3 + 1 || jobs[i].told != 1)
            fail("after-call: job " + std::to_string(i) + " came back with " + std::to_string(jobs[i].result) + ", told " +
                 std::to_string(jobs[i].told));
        DeleteFiber(jobs[i].fiber);
    }
    ConvertFiberToThread();
}

int main(int argc, char** argv) {
    check_after_on_fibers();
    if (argc < 2) {
        std::printf("usage: test_hooks <hooks.txt>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::printf("no fixtures (%s): skipped\n", argv[1]);
        return 77;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream f(line);
        std::string tag;
        f >> tag;
        checked++;
        if (tag == "W") {
            std::string code;
            size_t len;
            f >> code >> len;
            const auto c = unhex(code);
            if (vicious_loader_clwb_len(c.data()) != len) fail(line);
        } else if (tag == "P") {
            std::string code;
            int found;
            unsigned base, limit;
            size_t len;
            f >> code >> found >> base >> limit >> len;
            const auto c = unhex(code);
            uint8_t b = 0, l = 0;
            size_t n = 0;
            const int32_t got = vicious_loader_clwb_loop(c.data(), c.size(), &b, &l, &n);
            if (got != found || (found && (b != base || l != limit || n != len))) fail(line);
        } else if (tag == "F") {
            std::string a, b, flags;
            f >> a >> b >> flags;
            if (vicious_loader_cmp_flags(u64(a), u64(b)) != uint32_t(u64(flags))) fail(line);
        } else if (tag == "C") {
            std::string code, site, target;
            int yes;
            f >> code >> site >> target >> yes;
            const auto c = unhex(code);
            if (vicious_loader_is_call_to(c.data(), c.size(), uintptr_t(u64(site)), uintptr_t(u64(target))) != yes)
                fail(line);
        } else if (tag == "B") {
            std::string before, resume, replaced, code;
            f >> before >> resume >> replaced >> code;
            const auto r = unhex(replaced);
            uint8_t out[512];
            const size_t n = vicious_loader_before_thunk(uintptr_t(u64(before)), r.data(), r.size(),
                                                         uintptr_t(u64(resume)), out, sizeof out);
            if (n > sizeof out || hex(out, n) != code) fail(line.substr(0, 80));
        } else if (tag == "A") {
            std::string after, code;
            f >> after >> code;
            uint8_t out[128];
            const size_t n = vicious_loader_after_code(uintptr_t(u64(after)), out, sizeof out);
            if (n > sizeof out || hex(out, n) != code) fail(line);
        } else if (tag == "D") {
            std::string target, relay, hook, displaced, rips, code;
            int32_t jump;
            f >> target >> relay >> hook >> displaced >> rips >> code >> jump;
            const auto d = unhex(displaced);
            std::vector<size_t> at;
            if (rips != "-") {
                std::istringstream list(rips);
                std::string one;
                while (std::getline(list, one, ',')) at.push_back(std::stoul(one));
            }
            uint8_t out[64];
            size_t n = 0;
            int32_t j = 0;
            uintptr_t value = 0;
            const int32_t e = vicious_loader_detour_code(uintptr_t(u64(target)), d.data(), d.size(), at.data(),
                                                         at.size(), uintptr_t(u64(hook)), uintptr_t(u64(relay)), out,
                                                         &n, &j, &value);
            if (e != 0 || hex(out, n) != code || j != jump) fail(line.substr(0, 80));
        } else if (tag == "M" || tag == "L") {
            std::string kind;
            f >> kind;
            std::string want;
            std::getline(f, want);
            if (!want.empty() && want[0] == ' ') want.erase(0, 1);
            const uintptr_t at = address_of(kind);
            const std::string got = tag == "M" ? memory_at(at) : locate(at);
            // A module's name as its file is spelled, or as the loader spells it.
            if (_stricmp(got.c_str(), want.c_str()) != 0) fail(line + "  (got: " + got + ")");
        } else {
            checked--;
        }
    }
    std::printf("%d results checked, %d failures\n", checked, failures);
    return failures ? 1 : 0;
}
