// Static TLS of an executable mapped as a DLL (cpp\bridge\loader.h).
//
// An exe always gets TLS index 0, so title code reaches its thread-local
// block as `mov r64, gs:[0x58]` (the thread's TLS array) followed by
// `[r64]`, without reading `_tls_index`. Mapped as a DLL, the image gets
// another index. Its thread-locals are therefore put at the start of our own
// exe's block, which is entry 0 (tls_home.cpp), and its code runs as it is.
#include <windows.h>

#include <atomic>
#include <string>

#include "bridge/loader.h"
#include "loader/log.h"

namespace {

// The TLS index the title's image has (0xFFFFFFFF: none yet).
std::atomic<uint32_t> title_index{0xFFFFFFFFu};

}  // namespace

extern "C" uint32_t vicious_loader_title_tls_index(void) { return title_index.load(std::memory_order_relaxed); }

extern "C" int32_t vicious_loader_tls_redirect(uintptr_t base, uint32_t* tls_index_at, const char** why) {
    const uint32_t index = *tls_index_at;
    title_index.store(index, std::memory_order_relaxed);
    if (index == 0) return 1;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + size_t(dos->e_lfanew));
    const IMAGE_DATA_DIRECTORY& at = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
    if (at.VirtualAddress == 0) return *why = "the image has no TLS directory", 0;
    const auto& tls = *reinterpret_cast<const IMAGE_TLS_DIRECTORY64*>(base + at.VirtualAddress);
    const size_t raw = size_t(tls.EndAddressOfRawData - tls.StartAddressOfRawData);
    // 0: the default, 16 bytes; else the power of two is one less.
    const uint32_t power = (tls.Characteristics >> 20) & 15;
    size_t threads = 0;
    if (!vicious_loader_tls_home(reinterpret_cast<const void*>(tls.StartAddressOfRawData), raw, tls.SizeOfZeroFill,
                                 power ? size_t(1) << (power - 1) : 16, &threads, why))
        return 0;
    title_index.store(0, std::memory_order_relaxed);
    // `.data` is writable.
    *tls_index_at = 0;
    vicious::loader::log(vicious::loader::Level::Info, "tls",
                         "static TLS: the title's " + std::to_string(raw + tls.SizeOfZeroFill) +
                             " bytes of thread-locals lie at the start of our own block, where its code looks for them "
                             "(index 0; Windows gave its image " +
                             std::to_string(index) + "): none of its loads changed; written for " +
                             std::to_string(threads) + " threads that ran already");
    return 1;
}
