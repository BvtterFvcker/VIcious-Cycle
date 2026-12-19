// Small hooks in the title's code (cpp\bridge\loader.h): a `call rel32`
// redirected to a thunk (call-site redirect), or a function entry turned
// into a jump to one (entry hook). Same mechanism as the static TLS
// redirect (tls.cpp): generated code on a page within rel32 reach of the
// image, the title's bytes rewritten while no title code runs, after
// checking them.
//
// The thunk saves every volatile register, the flags and xmm0-5, calls a
// routine of ours with a pointer to the saved general registers
// (vicious_loader_regs_t), restores everything, runs the bytes it replaced
// (an entry hook's prologue; nothing for a call site) and jumps on to the
// original code: the title sees the same registers, flags and stack as
// without it. The routine runs on a 16-byte aligned stack with its shadow
// space.
//
// A routine may replace the saved `ret` (the return address of the call
// being made) with an after stub: the function then returns there, the
// stub calls a second routine with the function's rax and a slot to put
// the real return address in, and returns there with rax and xmm0 as the
// function left them.
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "bridge/loader.h"

namespace {

using Bytes = std::vector<uint8_t>;

void add(Bytes& c, std::initializer_list<uint8_t> bytes) { c.insert(c.end(), bytes); }
void add64(Bytes& c, uint64_t v) {
    for (int i = 0; i < 8; i++) c.push_back(uint8_t(v >> (8 * i)));
}

bool is_call_to(const uint8_t* code, size_t len, uintptr_t site, uintptr_t target) {
    if (len < 5 || code[0] != 0xE8) return false;
    int32_t rel;
    std::memcpy(&rel, code + 1, 4);
    return uintptr_t(int64_t(site) + 5 + int64_t(rel)) == target;
}

// The thunk: saves, calls `before`, restores, runs `replaced`, jumps to
// `resume`. Position independent.
Bytes before_thunk(uintptr_t before, const uint8_t* replaced, size_t len, uintptr_t resume) {
    Bytes c = {0x9C, 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53};
    add(c, {0x48, 0x81, 0xEC, 0x88, 0, 0, 0});  // sub rsp, 0x88
    for (uint8_t x = 0; x < 6; x++)
        add(c, {0xF3, 0x0F, 0x7F, uint8_t(0x44 | x << 3), 0x24, uint8_t(0x20 + 0x10 * x)});  // movdqu [rsp+..], xmmN
    add(c, {0x48, 0x8D, 0x8C, 0x24, 0x88, 0, 0, 0});  // lea rcx, [rsp+0x88]: the saved registers
    add(c, {0x48, 0xB8});
    add64(c, before);         // mov rax, before
    add(c, {0xFF, 0xD0});     // call rax
    for (uint8_t x = 0; x < 6; x++)
        add(c, {0xF3, 0x0F, 0x6F, uint8_t(0x44 | x << 3), 0x24, uint8_t(0x20 + 0x10 * x)});  // movdqu xmmN, [rsp+..]
    add(c, {0x48, 0x81, 0xC4, 0x88, 0, 0, 0});  // add rsp, 0x88
    add(c, {0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58, 0x9D});
    c.insert(c.end(), replaced, replaced + len);
    add(c, {0xFF, 0x25, 0, 0, 0, 0});  // jmp [rip]
    add64(c, resume);
    return c;
}

// The stub a function returns to when a before routine took its return.
Bytes after_code(uintptr_t after) {
    Bytes c = {0x48, 0x83, 0xEC, 0x08, 0x50, 0x48, 0x83, 0xEC, 0x30};  // sub rsp,8; push rax; sub rsp,0x30
    add(c, {0xF3, 0x0F, 0x7F, 0x44, 0x24, 0x20});                      // movdqu [rsp+0x20], xmm0
    add(c, {0x48, 0x89, 0xC1, 0x48, 0x8D, 0x54, 0x24, 0x38});          // mov rcx, rax; lea rdx, [rsp+0x38]
    add(c, {0x48, 0xB8});
    add64(c, after);
    add(c, {0xFF, 0xD0});                          // call rax
    add(c, {0xF3, 0x0F, 0x6F, 0x44, 0x24, 0x20});  // movdqu xmm0, [rsp+0x20]
    add(c, {0x48, 0x83, 0xC4, 0x30, 0x58, 0xC3});  // add rsp,0x30; pop rax; ret
    return c;
}

int32_t fail(vicious_loader_error_t* error, const std::string& text, uint32_t os_error = 0) {
    const size_t n = text.size() < sizeof error->text ? text.size() : sizeof error->text;
    std::memcpy(error->text, text.data(), n);
    error->len = n;
    error->os_error = os_error;
    return 1;
}

std::string hex(uintptr_t v) {
    char text[24];
    std::snprintf(text, sizeof text, "0x%llx", static_cast<unsigned long long>(v));
    return text;
}

// Bytes as two-digit hex in a list: [e8, 00, 12].
std::string listed(const uint8_t* bytes, size_t len) {
    std::string out = "[";
    for (size_t i = 0; i < len; i++) {
        char b[8];
        std::snprintf(b, sizeof b, i ? ", %02x" : "%02x", bytes[i]);
        out += b;
    }
    return out + "]";
}

// Our code on a fresh page near `near_to`, made executable.
int32_t place(uintptr_t near_to, const Bytes& code, uintptr_t& at, vicious_loader_error_t* error) {
    if (code.size() > 4096) return fail(error, "hook thunk too large");
    const uintptr_t page = vicious_loader_near_block(near_to, 0, 4096);
    if (!page) return fail(error, "no free page near the image");
    std::memcpy(reinterpret_cast<void*>(page), code.data(), code.size());
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(page), 4096, PAGE_EXECUTE_READ, &old))
        return fail(error, "VirtualProtect(hook thunk) failed: ", GetLastError());
    at = page;
    return 0;
}

// Writes `bytes` over the code at `at`, mapped code no thread is running.
int32_t write_code(uintptr_t at, const uint8_t* bytes, size_t len, vicious_loader_error_t* error) {
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(at), len, PAGE_EXECUTE_READWRITE, &old))
        return fail(error, "VirtualProtect(code) failed: ", GetLastError());
    std::memcpy(reinterpret_cast<void*>(at), bytes, len);
    VirtualProtect(reinterpret_cast<void*>(at), len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), len);
    return 0;
}

bool rel32(uintptr_t from_end, uintptr_t to, uint8_t out[4]) {
    const int64_t rel = int64_t(to) - int64_t(from_end);
    if (rel < INT32_MIN || rel > INT32_MAX) return false;
    const int32_t r = int32_t(rel);
    std::memcpy(out, &r, 4);
    return true;
}

size_t give(const Bytes& code, uint8_t* out, size_t room) {
    const size_t n = code.size() < room ? code.size() : room;
    std::memcpy(out, code.data(), n);
    return code.size();
}

}  // namespace

extern "C" int32_t vicious_loader_is_call_to(const uint8_t* code, size_t len, uintptr_t site, uintptr_t target) {
    return is_call_to(code, len, site, target);
}

// The thunk's and the after stub's code (pure, for the test); their full
// length (at most `room` bytes written).
extern "C" size_t vicious_loader_before_thunk(uintptr_t before, const uint8_t* replaced, size_t len, uintptr_t resume,
                                              uint8_t* out, size_t room) {
    return give(before_thunk(before, replaced, len, resume), out, room);
}
extern "C" size_t vicious_loader_after_code(uintptr_t after, uint8_t* out, size_t room) {
    return give(after_code(after), out, room);
}

// Redirects the `call target` at `site` to a thunk that runs `before`, then
// `target`. Refuses (and changes nothing) unless the 5 bytes there are that
// call.
extern "C" int32_t vicious_loader_redirect_call(uintptr_t site, uintptr_t target, uintptr_t before,
                                                vicious_loader_error_t* error) {
    const auto* found = reinterpret_cast<const uint8_t*>(site);
    if (!is_call_to(found, 5, site, target))
        return fail(error, "bytes at " + hex(site) + " are " + listed(found, 5) + ", not a call to " + hex(target));
    uintptr_t thunk = 0;
    if (place(site, before_thunk(before, nullptr, 0, target), thunk, error)) return 1;
    uint8_t call[5] = {0xE8};
    if (!rel32(site + 5, thunk, call + 1)) return fail(error, "hook thunk out of rel32 reach");
    return write_code(site, call, 5, error);
}

// Turns the function entry at `entry`, whose first bytes must be
// `prologue` (whole instructions, position independent, at least 5 bytes),
// into a jump to a thunk that runs `before`, then the prologue, then the
// function from `entry + len`. Refuses (and changes nothing) if the bytes
// differ.
extern "C" int32_t vicious_loader_hook_entry(uintptr_t entry, const uint8_t* prologue, size_t len, uintptr_t before,
                                             vicious_loader_error_t* error) {
    if (len < 5) return fail(error, "a prologue of " + std::to_string(len) + " bytes has no room for a jump");
    const auto* found = reinterpret_cast<const uint8_t*>(entry);
    if (std::memcmp(found, prologue, len) != 0)
        return fail(error, "bytes at " + hex(entry) + " are " + listed(found, len) + ", expected " + listed(prologue, len));
    uintptr_t thunk = 0;
    if (place(entry, before_thunk(before, prologue, len, entry + len), thunk, error)) return 1;
    Bytes jump(len, 0x90);
    jump[0] = 0xE9;
    if (!rel32(entry + 5, thunk, jump.data() + 1)) return fail(error, "hook thunk out of rel32 reach");
    return write_code(entry, jump.data(), len, error);
}

// Writes `now` over the code at `at` if the bytes there are `expected`
// (refuses, changing nothing, otherwise; the error names what is there).
extern "C" int32_t vicious_loader_patch_bytes(uintptr_t at, const uint8_t* expected, size_t len, const uint8_t* now,
                                              size_t now_len, vicious_loader_error_t* error) {
    const auto* found = reinterpret_cast<const uint8_t*>(at);
    if (std::memcmp(found, expected, len) != 0)
        return fail(error, "bytes at " + hex(at) + " are " + listed(found, len) + ", expected " + listed(expected, len));
    return write_code(at, now, now_len, error);
}

// The address of a stub that calls `after`; one per routine, made once.
extern "C" int32_t vicious_loader_hook_after_stub(uintptr_t after, uintptr_t* stub, vicious_loader_error_t* error) {
    static std::mutex lock;
    static std::vector<std::pair<uintptr_t, uintptr_t>> made;
    static std::atomic<uintptr_t> last{0};
    std::lock_guard<std::mutex> hold(lock);
    for (const auto& [routine, at] : made)
        if (routine == after) {
            *stub = at;
            return 0;
        }
    // Anywhere does: the stub is reached by a return, not a rel32.
    const uintptr_t n = last.load(std::memory_order_relaxed);
    uintptr_t at = 0;
    if (place(n ? n : after, after_code(after), at, error)) return 1;
    last.store(at, std::memory_order_relaxed);
    made.emplace_back(after, at);
    *stub = at;
    return 0;
}
