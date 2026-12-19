// Something of ours done right after one call in the title's code returns,
// whatever the function called takes and returns (cpp\bridge\loader.h).
//
// The call (`E8 rel32`) is aimed at a stub that names the site and jumps to
// a thunk (after.asm). The thunk keeps the return address aside, puts its
// own second half in its place and jumps to the function the title called,
// which so runs with the argument registers (rcx, rdx, r8, r9, r10, xmm0 to
// xmm3) and the stack exactly as the title set them. When it returns, the
// thunk calls what was asked for, with the first argument (rcx) the
// function was called with, and returns to the title with the function's
// rax and xmm0. While the function runs, a walk of the thread's stack is
// wrong above it: the address it returns to is no function's.
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <mutex>
#include <string>
#include <vector>

#include "bridge/loader.h"
#include "loader/log.h"

extern "C" void vicious_loader_after_thunk();

namespace {

// A site: the function its call named, and what runs after it (with the
// call's rcx and the site's cookie). Written once, before its call is
// changed (no title code runs then), and only read after: three words read
// without a lock, so nothing on the call's path can wait.
struct Site {
    std::atomic<uintptr_t> callee{0};
    std::atomic<uintptr_t> after{0};
    std::atomic<uintptr_t> cookie{0};
};

constexpr size_t kMost = 256;
Site sites[kMost];
// Sites taken; only vicious_loader_after_stub_c (under `taking`) adds one.
std::atomic<size_t> taken{0};
std::mutex taking;

// Returns met with no call entered on their thread (must be 0; the process ends).
std::atomic<uint64_t> unpaired{0};
// Routines that threw, caught (the hook guard's line: must be 0).
std::atomic<uint64_t> routine_panics{0};

struct Call {
    size_t site;
    uintptr_t back;
    uintptr_t first;
};

// The calls under way on this thread.
thread_local std::vector<Call> under_way;

// A routine threw: counted, and named the first 16 times.
__declspec(noinline) void routine_panicked(size_t site, const char* what) noexcept {
    const uint64_t n = routine_panics.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n > 16) return;
    try {
        const std::string text = "hook guard: after-call routine of site " + std::to_string(site) + " panicked (" +
                                 what + "); skipped, the title goes on (after-call routines' panics " +
                                 std::to_string(n) + ", must be 0)";
        std::fprintf(stderr, "%s\n", text.c_str());
        vicious::loader::log(vicious::loader::Level::Error, "after", text);
    } catch (...) {
    }
}

}  // namespace

extern "C" uintptr_t vicious_loader_after_enter(size_t site, uintptr_t back, uintptr_t first) {
    under_way.push_back({site, back, first});
    return sites[site].callee.load(std::memory_order_acquire);
}

extern "C" uintptr_t vicious_loader_after_leave() {
    if (under_way.empty()) {
        // No return address to go back to: nothing can go on. Said, then ended.
        unpaired.fetch_add(1, std::memory_order_relaxed);
        const std::string text =
            "vicious: after-call stub reached with no call entered on this thread (vicious-loader after); ending the "
            "process";
        std::fprintf(stderr, "%s\n", text.c_str());
        vicious::loader::log(vicious::loader::Level::Error, "after", text);
        std::abort();
    }
    const Call call = under_way.back();
    under_way.pop_back();
    const Site& s = sites[call.site];
    // Our routine only: the title's function has returned already. What it
    // throws is caught and named; the title goes on as if no routine ran.
    const uintptr_t after = s.after.load(std::memory_order_acquire);
    const uintptr_t cookie = s.cookie.load(std::memory_order_relaxed);
    try {
        reinterpret_cast<void (*)(uintptr_t, uintptr_t)>(after)(call.first, cookie);
    } catch (const std::exception& e) {
        routine_panicked(call.site, e.what());
    } catch (...) {
        routine_panicked(call.site, "(not a text)");
    }
    return call.back;
}

extern "C" uint64_t vicious_loader_after_unpaired(void) { return unpaired.load(std::memory_order_relaxed); }

extern "C" uint64_t vicious_loader_after_routine_panics(void) {
    return routine_panics.load(std::memory_order_relaxed);
}

namespace {

int32_t take_site(uintptr_t target, const uint8_t old[5], uintptr_t after, uintptr_t cookie, uintptr_t* stub);

}  // namespace

extern "C" int32_t vicious_loader_after_stub_c(uintptr_t target, const uint8_t old[5],
                                               void (*after)(uintptr_t first, uintptr_t cookie), uintptr_t cookie,
                                               uintptr_t* stub) {
    return take_site(target, old, reinterpret_cast<uintptr_t>(after), cookie, stub);
}

namespace {

int32_t take_site(uintptr_t target, const uint8_t old[5], uintptr_t after, uintptr_t cookie, uintptr_t* stub) {
    constexpr size_t kStub = 24;
    int32_t rel;
    std::memcpy(&rel, old + 1, 4);
    const uintptr_t callee = target + 5 + uintptr_t(intptr_t(rel));
    size_t site;
    {
        std::lock_guard<std::mutex> lock(taking);
        site = taken.load(std::memory_order_relaxed);
        if (site >= kMost) return 1;
        Site& s = sites[site];
        s.callee.store(callee, std::memory_order_release);
        s.after.store(after, std::memory_order_release);
        s.cookie.store(cookie, std::memory_order_release);
        // Published before the call is changed, with release order.
        taken.store(site + 1, std::memory_order_release);
    }
    // `mov r11, site; mov rax, thunk; jmp rax`, in a page of its own.
    uint8_t code[kStub];
    std::memset(code, 0xCC, sizeof code);
    const uint64_t site64 = site;
    const uint64_t thunk = reinterpret_cast<uint64_t>(&vicious_loader_after_thunk);
    code[0] = 0x49;
    code[1] = 0xBB;
    std::memcpy(code + 2, &site64, 8);
    code[10] = 0x48;
    code[11] = 0xB8;
    std::memcpy(code + 12, &thunk, 8);
    code[20] = 0xFF;
    code[21] = 0xE0;
    void* page = VirtualAlloc(nullptr, kStub, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!page) return 1;
    std::memcpy(page, code, kStub);
    DWORD was = 0;
    VirtualProtect(page, kStub, PAGE_EXECUTE_READ, &was);
    *stub = reinterpret_cast<uintptr_t>(page);
    return 0;
}

}  // namespace
