// Fewer of the title's TLS loads made thunk calls (tlspass.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vicious::loader::tlspass {

// A function's bounds from the image's .pdata, offsets in the image.
struct Function {
    uint32_t begin = 0, end = 0;
};

// The image's .pdata functions, sorted by start (none when it has none).
std::vector<Function> functions(uintptr_t base);

struct Counts {
    size_t guards = 0;           // checks before a thread-local is first used, found
    size_t loads_inline = 0;     // loads right after them put inline (no thunk call)
    size_t index_reads = 0;      // reads of `_tls_index`, each proven to reach only [array + index * 8]
    size_t loads_native = 0;     // loads left as they are: they reach only those reads
    size_t reads_rewritten = 0;  // those reads made [array], where a thunk call's result reaches them
};

// `mov dst, [base + index * 8]` at `at` (`len` bytes) to become `mov dst, [base]`.
struct Rewrite {
    size_t at = 0;
    size_t len = 0;
    uint8_t dst = 0, base = 0;
};

// One executable section, writable, before any title code runs: `code` is
// `len` bytes at image offset `rva`; the system's index for the image is
// `index`. The check before each thread-local's first use stays as it is;
// the `mov r, gs:[0x58]; mov r, [r]` right after it goes inline (`mov r,
// gs:[0x58]; mov r, [r + index * 8]`) in the room the check's shorter
// encoding leaves. The offsets of those loads (which the thunk patch must
// leave) go into `leave`.
void guards(uint8_t* code, size_t len, uint32_t rva, uint32_t index, const std::vector<Function>& fs,
            std::vector<size_t>& leave, Counts& counts);

// Whether `_tls_index` (at image offset `index_rva`) can keep the system's
// index: every read of it reaches only `[array + index * 8]` reads whose
// array is a `gs:[0x58]` load of the same function on every path. Then the
// loads that reach only such reads stay as they are (into `native`), the
// others stay thunk calls, and such reads a thunk call's result reaches
// become `[array]` (into `rewrites`). Changes nothing. False, with `why`,
// when that cannot be proven: then the index must be 0 and every load a
// thunk call. `leave` (sorted) are loads already inline.
bool keep_index(const uint8_t* code, size_t len, uint32_t rva, uint32_t index_rva, const std::vector<Function>& fs,
                const std::vector<size_t>& leave, std::vector<size_t>& native, std::vector<Rewrite>& rewrites,
                Counts& counts, std::string& why);

void apply(uint8_t* code, const Rewrite& r);

}  // namespace vicious::loader::tlspass
