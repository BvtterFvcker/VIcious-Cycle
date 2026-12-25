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

// Returns met with no call entered at their place (must be 0; the process ends).
std::atomic<uint64_t> unpaired{0};
// Routines that threw, caught (the hook guard's line: must be 0).
std::atomic<uint64_t> routine_panics{0};

struct Call {
    uintptr_t slot;
    size_t site;
    uintptr_t back;
    uintptr_t first;
};

// The calls under way, by the place on the stack their return address was
// taken from. The title's jobs run on fibers: a call can return on another
// thread than the one it was made on, with calls of other jobs made on either
// thread in between. Its place on its own stack is no other call's until it
// returns.
struct alignas(64) Shard {
    SRWLOCK lock = SRWLOCK_INIT;
    std::vector<Call> calls;
};
constexpr unsigned kShardBits = 5;
Shard under_way[size_t(1) << kShardBits];

Shard& shard_of(uintptr_t slot) {
    return under_way[size_t((uint64_t(slot) >> 3) * 0x9e3779b97f4a7c15ull >> (64 - kShardBits))];
}

// The call whose return address was at `slot`, taken out; false: none.
bool take_call(uintptr_t slot, Call& call) {
    Shard& s = shard_of(slot);
    AcquireSRWLockExclusive(&s.lock);
    bool found = false;
    for (size_t i = s.calls.size(); i-- > 0;)
        if (s.calls[i].slot == slot) {
            call = s.calls[i];
            s.calls[i] = s.calls.back();
            s.calls.pop_back();
            found = true;
            break;
        }
    ReleaseSRWLockExclusive(&s.lock);
    return found;
}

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

// `slot`: where the title's return address stands.
extern "C" uintptr_t vicious_loader_after_enter(size_t site, const uintptr_t* slot, uintptr_t first) {
    Shard& s = shard_of(uintptr_t(slot));
    AcquireSRWLockExclusive(&s.lock);
    s.calls.push_back({uintptr_t(slot), site, *slot, first});
    ReleaseSRWLockExclusive(&s.lock);
    return sites[site].callee.load(std::memory_order_acquire);
}

// `slot`: where it stood when the function returned.
extern "C" uintptr_t vicious_loader_after_leave(uintptr_t slot) {
    Call call{};
    if (!take_call(slot, call)) {
        // No return address to go back to: nothing can go on. Said, then ended.
        unpaired.fetch_add(1, std::memory_order_relaxed);
        const std::string text =
            "vicious: after-call stub reached with no call entered at its place (vicious-loader after); ending the "
            "process";
        std::fprintf(stderr, "%s\n", text.c_str());
        vicious::loader::log(vicious::loader::Level::Error, "after", text);
        std::abort();
    }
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

extern "C" int32_t vicious_loader_after_stub_c(uintptr_t target, const uint8_t old[5],
                                               void (*after)(uintptr_t first, uintptr_t cookie), uintptr_t cookie,
                                               uintptr_t* stub) {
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
        s.after.store(reinterpret_cast<uintptr_t>(after), std::memory_order_release);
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
