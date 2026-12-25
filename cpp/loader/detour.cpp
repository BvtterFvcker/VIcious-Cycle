// Detours: our code in place of a title function, which stays callable
// (cpp\bridge\loader.h).
//
//   function:  jmp relay              ; E9 rel32, over its first instructions
//   relay:     jmp [rip+0]; <hook>    ; FF 25 00000000, imm64
//   original:  <the instructions the jump displaced>
//              jmp [rip+0]; <function + their length>
//
// The relay and the copy lie in a page of ours within reach of a 32-bit
// jump of the function (vicious_loader_near_block); the hook may lie
// anywhere. Calling `original` runs the function as it was: no register is
// touched on either way, and from the end of the displaced instructions on
// the function's frame and unwind data are its own (a stack walk from
// inside it passes through the hook's frame to the title's caller). The
// copy itself has no unwind data: a walk of a thread caught in those few
// instructions reads it as a leaf.
//
// shortcut: there is no instruction decoder here. The caller names the
// displaced bytes (whole instructions, five bytes or more, from the
// disassembly of the one build the hook is for), and they are compared with
// the image before anything is written, so another build is refused and
// not broken. A moved instruction needs one thing changed, a RIP-relative
// displacement, and the caller says where those lie. Relative branches and
// calls cannot be displaced, nor can instructions another branch of the
// function jumps to.
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "bridge/loader.h"
#include "loader/log.h"

namespace {

// `jmp [rip+0]`, followed by the address.
constexpr uint8_t kJump[6] = {0xFF, 0x25, 0, 0, 0, 0};
constexpr size_t kJumpLen = sizeof kJump + 8;
// The most bytes a detour displaces: a five-byte jump can end inside an
// instruction of up to fifteen.
constexpr size_t kMaxDisplaced = 19;
// One detour's room in a page: the relay, the copy and the jump back.
constexpr size_t kSlot = (kJumpLen + kMaxDisplaced + kJumpLen + 15) / 16 * 16;
constexpr size_t kPage = 0x1000;
// How far from a function a page of an earlier detour may lie to serve it
// too. A new page lies within 1 GiB (tls.cpp's near block), and a 32-bit
// displacement reaches 2 GiB: the rest is for what the displaced
// instructions address, elsewhere in the function's image.
constexpr uintptr_t kReach = 0x60000000;

// Our pages and how much of each is used.
std::mutex pages_lock;
std::vector<std::pair<uintptr_t, size_t>> pages;

struct Error {
    int32_t code = 0;
    uintptr_t value = 0;
};

Error fail(int32_t code, uintptr_t value) { return {code, value}; }

bool fits(int64_t v) { return v >= INT32_MIN && v <= INT32_MAX; }

void put32(uint8_t* at, int32_t v) { std::memcpy(at, &v, 4); }
void put64(uint8_t* at, uint64_t v) { std::memcpy(at, &v, 8); }

// A page of ours near `target` with `room` bytes free (pages_lock held): its
// index in `pages`.
Error slot_near(uintptr_t target, size_t& index, size_t room = kSlot) {
    for (index = 0; index < pages.size(); index++) {
        const auto [page, used] = pages[index];
        const uintptr_t distance = page > target ? page - target : target - page;
        if (distance <= kReach && used + room <= kPage) return {};
    }
    const uintptr_t page = vicious_loader_near_block(target, 0, 4096);
    if (!page) return fail(VICIOUS_LOADER_DETOUR_NO_ROOM, target);
    pages.emplace_back(page, 0);
    index = pages.size() - 1;
    return {};
}

// Writes `code` at `at` in our page `page`, executable whenever code in it
// can run (other slots of it may be running now).
Error write_in_page(uintptr_t page, uintptr_t at, const uint8_t* code, size_t len) {
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(page), kPage, PAGE_EXECUTE_READWRITE, &old))
        return fail(VICIOUS_LOADER_DETOUR_PROTECT, page);
    std::memcpy(reinterpret_cast<void*>(at), code, len);
    VirtualProtect(reinterpret_cast<void*>(page), kPage, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), len);
    return {};
}

// The function's first `len` bytes: a jump of displacement `jump`, and
// traps over what is left of the last instruction.
Error write_entry(uintptr_t target, size_t len, int32_t jump) {
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(target), len, PAGE_EXECUTE_READWRITE, &old))
        return fail(VICIOUS_LOADER_DETOUR_PROTECT, target);
    auto* entry = reinterpret_cast<uint8_t*>(target);
    entry[0] = 0xE9;
    put32(entry + 1, jump);
    std::memset(entry + 5, 0xCC, len - 5);
    VirtualProtect(reinterpret_cast<void*>(target), len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(target), len);
    return {};
}

// The relay, the copy and the jump back of a detour of `target` placed at
// `relay` (pure); `code` has room for kSlot bytes.
Error detour_code(uintptr_t target, const uint8_t* displaced, size_t len, const size_t* rip_relative, size_t rip_count,
                  uintptr_t hook, uintptr_t relay, uint8_t* code, size_t& code_len, int32_t& jump) {
    const uintptr_t copy = relay + kJumpLen;
    std::memcpy(code, kJump, sizeof kJump);
    put64(code + sizeof kJump, hook);
    std::memcpy(code + kJumpLen, displaced, len);
    for (size_t i = 0; i < rip_count; i++) {
        // The operand is where it was; the instruction is not.
        const size_t at = rip_relative[i];
        const size_t field = kJumpLen + at;
        int32_t old;
        std::memcpy(&old, code + field, 4);
        const uintptr_t aimed = target + at + 4 + uintptr_t(intptr_t(old));
        const int64_t now = int64_t(aimed) - int64_t(copy + at + 4);
        if (!fits(now)) return fail(VICIOUS_LOADER_DETOUR_REACH, aimed);
        put32(code + field, int32_t(now));
    }
    std::memcpy(code + kJumpLen + len, kJump, sizeof kJump);
    put64(code + kJumpLen + len + sizeof kJump, target + len);
    code_len = kJumpLen + len + kJumpLen;
    const int64_t to = int64_t(relay) - int64_t(target + 5);
    if (!fits(to)) return fail(VICIOUS_LOADER_DETOUR_REACH, relay);
    jump = int32_t(to);
    return {};
}

std::string hex(uintptr_t v) {
    char text[24];
    std::snprintf(text, sizeof text, "0x%llx", static_cast<unsigned long long>(v));
    return text;
}

int32_t give(Error e, uintptr_t* value) {
    *value = e.value;
    return e.code;
}

// The 32-bit displacement that takes a five-byte jump or call at `target`
// to `hook`: to the hook itself where it is in reach, else to a relay
// (`jmp [rip+0]; <hook>`) in a page of ours near `target`.
Error reach(uintptr_t target, uintptr_t hook, int32_t& jump) {
    const int64_t direct = int64_t(hook) - int64_t(target + 5);
    if (fits(direct)) {
        jump = int32_t(direct);
        return {};
    }
    std::lock_guard<std::mutex> lock(pages_lock);
    size_t index;
    if (const Error e = slot_near(target, index); e.code) return e;
    const auto [page, used] = pages[index];
    const uintptr_t relay = page + used;
    const int64_t to = int64_t(relay) - int64_t(target + 5);
    if (!fits(to)) return fail(VICIOUS_LOADER_DETOUR_REACH, relay);
    uint8_t code[kJumpLen];
    std::memcpy(code, kJump, sizeof kJump);
    put64(code + sizeof kJump, hook);
    if (const Error e = write_in_page(page, relay, code, sizeof code); e.code) return e;
    pages[index].second = used + kSlot;
    jump = int32_t(to);
    return {};
}

Error patch(uintptr_t target, const uint8_t* old, size_t len, const uint8_t* now, size_t now_len) {
    if (len == 0 || now_len != len) return fail(VICIOUS_LOADER_DETOUR_LENGTH, now_len);
    if (std::memcmp(reinterpret_cast<const void*>(target), old, len) != 0)
        return fail(VICIOUS_LOADER_DETOUR_OTHER_CODE, target);
    DWORD before = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(target), len, PAGE_EXECUTE_READWRITE, &before))
        return fail(VICIOUS_LOADER_DETOUR_PROTECT, target);
    std::memcpy(reinterpret_cast<void*>(target), now, len);
    VirtualProtect(reinterpret_cast<void*>(target), len, before, &before);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(target), len);
    return {};
}

}  // namespace

// Puts `hook` in place of the function at `target`, whose first bytes are
// `displaced`, and stores in `original` what to call for the function as it
// was, before the first call can reach the hook.
extern "C" int32_t vicious_loader_detour(uintptr_t target, const uint8_t* displaced, size_t len,
                                         const size_t* rip_relative, size_t rip_count, uintptr_t hook,
                                         uintptr_t* original, uintptr_t* value) {
    if (len < 5 || len > kMaxDisplaced) return give(fail(VICIOUS_LOADER_DETOUR_LENGTH, len), value);
    for (size_t i = 0; i < rip_count; i++)
        if (rip_relative[i] + 4 > len) return give(fail(VICIOUS_LOADER_DETOUR_DISPLACEMENT, rip_relative[i]), value);
    if (std::memcmp(reinterpret_cast<const void*>(target), displaced, len) != 0)
        return give(fail(VICIOUS_LOADER_DETOUR_OTHER_CODE, target), value);
    std::lock_guard<std::mutex> lock(pages_lock);
    size_t index;
    if (const Error e = slot_near(target, index); e.code) return give(e, value);
    const auto [page, used] = pages[index];
    const uintptr_t relay = page + used;
    uint8_t code[kSlot];
    size_t code_len = 0;
    int32_t jump = 0;
    if (const Error e = detour_code(target, displaced, len, rip_relative, rip_count, hook, relay, code, code_len, jump);
        e.code)
        return give(e, value);
    if (const Error e = write_in_page(page, relay, code, code_len); e.code) return give(e, value);
    pages[index].second = used + kSlot;
    std::atomic_ref<uintptr_t>(*original).store(relay + kJumpLen, std::memory_order_release);
    if (const Error e = write_entry(target, len, jump); e.code) return give(e, value);
    vicious::loader::log(vicious::loader::Level::Trace, "detour",
                         "detour: placed target=" + hex(target) + " relay=" + hex(relay) + " hook=" + hex(hook));
    return 0;
}

// The detour's code for a relay at `relay` (pure, for the test): `out` has
// room for 64 bytes.
extern "C" int32_t vicious_loader_detour_code(uintptr_t target, const uint8_t* displaced, size_t len,
                                              const size_t* rip_relative, size_t rip_count, uintptr_t hook,
                                              uintptr_t relay, uint8_t* out, size_t* out_len, int32_t* jump,
                                              uintptr_t* value) {
    size_t n = 0;
    int32_t j = 0;
    const Error e = detour_code(target, displaced, len, rip_relative, rip_count, hook, relay, out, n, j);
    *out_len = n;
    *jump = j;
    return give(e, value);
}

// Puts `hook` in place of the function at `target` for good: its entry
// jumps to the hook (directly, or through a relay in a page of ours when
// the hook is out of a 32-bit jump's reach) and nothing that can run the
// function as it was is kept.
extern "C" int32_t vicious_loader_replace(uintptr_t target, const uint8_t* entry, size_t len, uintptr_t hook,
                                          uintptr_t* value) {
    if (len < 5 || len > kMaxDisplaced) return give(fail(VICIOUS_LOADER_DETOUR_LENGTH, len), value);
    if (std::memcmp(reinterpret_cast<const void*>(target), entry, len) != 0)
        return give(fail(VICIOUS_LOADER_DETOUR_OTHER_CODE, target), value);
    int32_t jump = 0;
    if (const Error e = reach(target, hook, jump); e.code) return give(e, value);
    if (const Error e = write_entry(target, len, jump); e.code) return give(e, value);
    vicious::loader::log(vicious::loader::Level::Trace, "detour",
                         "replacement: placed target=" + hex(target) + " hook=" + hex(hook));
    return 0;
}

// Makes the call at `target` (the five bytes `old`: E8 and a 32-bit
// displacement) call `hook` in place of the function it named.
extern "C" int32_t vicious_loader_call_site(uintptr_t target, const uint8_t old[5], uintptr_t hook, uintptr_t* value) {
    if (old[0] != 0xE8 || std::memcmp(reinterpret_cast<const void*>(target), old, 5) != 0)
        return give(fail(VICIOUS_LOADER_DETOUR_OTHER_CODE, target), value);
    int32_t to = 0;
    if (const Error e = reach(target, hook, to); e.code) return give(e, value);
    uint8_t now[5] = {0xE8};
    put32(now + 1, to);
    return give(patch(target, old, 5, now, 5), value);
}

// Writes `now` over the bytes `old` of title code at `target` (whole
// instructions of the same length).
extern "C" int32_t vicious_loader_patch(uintptr_t target, const uint8_t* old, size_t len, const uint8_t* now,
                                        size_t now_len, uintptr_t* value) {
    return give(patch(target, old, len, now, now_len), value);
}

// Puts `stub` (position-independent code that ends in `ret`) in a page of
// ours near `target` and writes a call to it over the instructions `old`
// there (what is left of them becomes no-ops).
extern "C" int32_t vicious_loader_call_stub(uintptr_t target, const uint8_t* old, size_t len, const uint8_t* stub,
                                            size_t stub_len, uintptr_t* value) {
    if (len < 5 || len > kMaxDisplaced) return give(fail(VICIOUS_LOADER_DETOUR_LENGTH, len), value);
    const size_t room = (stub_len + kSlot - 1) / kSlot * kSlot;
    if (room == 0 || room > kPage) return give(fail(VICIOUS_LOADER_DETOUR_LENGTH, stub_len), value);
    uintptr_t at;
    {
        std::lock_guard<std::mutex> lock(pages_lock);
        size_t index;
        if (const Error e = slot_near(target, index, room); e.code) return give(e, value);
        const auto [page, used] = pages[index];
        if (const Error e = write_in_page(page, page + used, stub, stub_len); e.code) return give(e, value);
        pages[index].second = used + room;
        at = page + used;
    }
    const int64_t to = int64_t(at) - int64_t(target + 5);
    if (!fits(to)) return give(fail(VICIOUS_LOADER_DETOUR_REACH, at), value);
    std::vector<uint8_t> now(len, 0x90);
    now[0] = 0xE8;
    put32(now.data() + 1, int32_t(to));
    return give(patch(target, old, len, now.data(), len), value);
}

extern "C" uintptr_t vicious_loader_near_block(uintptr_t base, size_t size, size_t len) {
    constexpr uintptr_t kGranule = 0x10000;
    // The search spans 1 GiB each side, so every call site stays in reach.
    if (size >= (size_t(1) << 30)) return 0;
    const auto up = [](uintptr_t v) { return (v + kGranule - 1) / kGranule * kGranule; };
    const uintptr_t above = up(base + size);
    const uintptr_t below_step = up(len);
    for (uintptr_t k = 0; k < (uintptr_t(1) << 14); ++k) {
        // Below the image first, then above it.
        const uintptr_t back = below_step + k * kGranule;
        if (base >= back) {
            if (void* p = VirtualAlloc(reinterpret_cast<void*>(base - back), len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))
                return reinterpret_cast<uintptr_t>(p);
        }
        if (void* p = VirtualAlloc(reinterpret_cast<void*>(above + k * kGranule), len, MEM_COMMIT | MEM_RESERVE,
                                   PAGE_READWRITE))
            return reinterpret_cast<uintptr_t>(p);
    }
    return 0;
}
