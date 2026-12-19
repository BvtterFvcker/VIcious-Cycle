// Stubs for imports nobody implements yet (cpp\bridge\loader.h).
//
// Each unresolved import gets 32 bytes of generated code:
//
//   mov rcx, <site>                  ; 48 B9 imm64
//   mov rax, <unimplemented_import>  ; 48 B8 imm64
//   jmp rax                          ; FF E0
//
// The jump keeps the title's return address on the stack, so the handler
// returns straight to the caller: bring-up shows exactly which API to
// write next, instead of failing at load time.
#include <windows.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>

#include "bridge/loader.h"
#include "loader/log.h"

namespace {

using vicious::loader::Level;
using vicious::loader::log;

// One unresolved import. Leaked: lives as long as the process.
struct Site {
    std::string dll;
    std::string symbol;
    uint32_t policy;
    std::atomic<uint64_t> calls{0};
};

constexpr size_t kThunkSize = 32;

uint64_t __stdcall unimplemented_import(Site* site) {
    const uint64_t previous = site->calls.fetch_add(1, std::memory_order_relaxed);
    if (site->policy == VICIOUS_LOADER_RETURN_ZERO) {
        if (previous == 0)
            log(Level::Warn, "thunks",
                "unimplemented import: called, returning 0 dll=" + site->dll + " symbol=" + site->symbol);
        return 0;
    }
    log(Level::Error, "thunks", "unimplemented import: called dll=" + site->dll + " symbol=" + site->symbol);
    // Into the crash log too: abort ends the process without running the
    // handlers that write it.
    const std::string text = "vicious: unimplemented import " + site->dll + "!" + site->symbol + " called";
    vicious_loader_log_crash(text.data(), text.size());
    if (IsDebuggerPresent()) DebugBreak();
    std::abort();
}

}  // namespace

struct vicious_loader_thunks {
    uint8_t* base;
    size_t len;
    size_t used;
};

extern "C" vicious_loader_thunks_t* vicious_loader_thunks_new(size_t count, uint32_t* error) {
    const size_t want = (count ? count : 1) * kThunkSize;
    const size_t len = (want + 4095) / 4096 * 4096;
    auto* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!base) {
        *error = GetLastError();
        return nullptr;
    }
    return new vicious_loader_thunks{base, len, 0};
}

extern "C" int vicious_loader_thunks_emit(vicious_loader_thunks_t* block, const char* dll, size_t dll_len,
                                          const char* symbol, size_t symbol_len, uint32_t policy, uintptr_t* out) {
    if (block->used + kThunkSize > block->len) return 0;
    auto* site = new Site{std::string(dll, dll_len), std::string(symbol, symbol_len), policy};
    uint8_t code[kThunkSize];
    std::memset(code, 0xCC, sizeof code);  // int3 padding
    const uint64_t site_at = reinterpret_cast<uint64_t>(site);
    const uint64_t handler = reinterpret_cast<uint64_t>(&unimplemented_import);
    code[0] = 0x48;
    code[1] = 0xB9;
    std::memcpy(code + 2, &site_at, 8);
    code[10] = 0x48;
    code[11] = 0xB8;
    std::memcpy(code + 12, &handler, 8);
    code[20] = 0xFF;
    code[21] = 0xE0;
    uint8_t* at = block->base + block->used;
    std::memcpy(at, code, kThunkSize);
    block->used += kThunkSize;
    *out = reinterpret_cast<uintptr_t>(at);
    return 1;
}

extern "C" uint32_t vicious_loader_thunks_seal(vicious_loader_thunks_t* block) {
    DWORD old = 0;
    // Title code may hold these addresses for the life of the process: the
    // memory is never given back.
    if (!VirtualProtect(block->base, block->len, PAGE_EXECUTE_READ, &old)) return GetLastError();
    FlushInstructionCache(GetCurrentProcess(), block->base, block->len);
    delete block;
    return 0;
}

extern "C" void vicious_loader_thunks_drop(vicious_loader_thunks_t* block) { delete block; }
