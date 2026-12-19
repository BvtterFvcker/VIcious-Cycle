// Static TLS of an executable mapped as a DLL (cpp\bridge\loader.h).
//
// An exe always gets TLS index 0, so title code reaches its thread-local
// block as `mov r64, gs:[0x58]` (the thread's TLS array) followed by
// `[r64]`, without reading `_tls_index`. Mapped as a DLL, the image gets
// another index. Every such load becomes a call to a thunk that yields
// `&array[index]` instead, and the image's `_tls_index` (which CRT code
// does read, and adds to the array pointer) is set to 0. tlspass.cpp first
// puts loads inline where that is proven to do the same, and keeps the
// system's index in `_tls_index` where every read of it is accounted for:
// fewer thunk calls.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <string>
#include <vector>

#include "bridge/loader.h"
#include "loader/log.h"
#include "loader/tlspass.h"

namespace {

// `mov r64, gs:[0x58]` is `65 REX 8B ModRM 25 58 00 00 00`.
constexpr size_t kLoadLen = 9;
constexpr size_t kThunkSize = 32;

// The TLS index the system gave the title's image (0xFFFFFFFF: none yet).
std::atomic<uint32_t> title_index{0xFFFFFFFFu};

}  // namespace

extern "C" uint32_t vicious_loader_title_tls_index(void) { return title_index.load(std::memory_order_relaxed); }

namespace {

// Every load but those at `skip` (sorted offsets) made a thunk call.
size_t patch_loads(uint8_t* code, size_t len, uintptr_t at, uintptr_t thunks, const std::vector<size_t>& skip) {
    size_t count = 0;
    size_t i = 0;
    auto next_skip = skip.begin();
    while (i + kLoadLen <= len) {
        while (next_skip != skip.end() && *next_skip < i) ++next_skip;
        if (next_skip != skip.end() && *next_skip == i) {
            i += kLoadLen;
            continue;
        }
        const uint8_t* c = code + i;
        const uint8_t rex = c[1];
        const size_t reg = size_t((c[3] >> 3) & 7) | ((rex & 4) ? 8 : 0);
        // A byte match, not a decode. In the title all 53,246 hits are
        // instruction starts and none is missed (checked against a full
        // disassembly); decode the code if another title shows one.
        if (c[0] == 0x65 && (rex == 0x48 || rex == 0x4C) && c[2] == 0x8B && (c[3] & 0xC7) == 0x04 && c[4] == 0x25 &&
            c[5] == 0x58 && c[6] == 0 && c[7] == 0 && c[8] == 0 && reg != 4) {
            const int64_t rel = int64_t(thunks + reg * kThunkSize) - int64_t(at + i + 5);
            const int32_t rel32 = int32_t(rel);
            code[i] = 0xE8;
            std::memcpy(code + i + 1, &rel32, 4);
            const uint8_t nop4[4] = {0x0F, 0x1F, 0x40, 0x00};
            std::memcpy(code + i + 5, nop4, 4);
            ++count;
            i += kLoadLen;
        } else {
            ++i;
        }
    }
    return count;
}

bool on_unless_off(const char* name) {
    char value[16] = {};
    const DWORD n = GetEnvironmentVariableA(name, value, sizeof value);
    return !(n == 1 && value[0] == '0');
}

}  // namespace

extern "C" size_t vicious_loader_tls_patch(uint8_t* code, size_t len, uintptr_t at, uintptr_t thunks) {
    return patch_loads(code, len, at, thunks, {});
}

extern "C" void vicious_loader_tls_thunk_code(uint32_t index, uint8_t out[512]) {
    // One thunk per register: `mov r, gs:[0x58]; lea r, [r + index * 8];
    // ret` (flags untouched, like the load it replaces).
    std::memset(out, 0, 512);
    const uint32_t disp = index * 8;
    for (uint8_t reg = 0; reg < 16; ++reg) {
        const uint8_t r = reg >> 3, low = reg & 7;
        uint8_t* p = out + size_t(reg) * kThunkSize;
        size_t n = 0;
        const uint8_t load[] = {0x65, uint8_t(0x48 | r << 2), 0x8B, uint8_t(low << 3 | 4), 0x25, 0x58, 0, 0, 0};
        std::memcpy(p, load, sizeof load);
        n += sizeof load;
        p[n++] = uint8_t(0x48 | r << 2 | r);
        p[n++] = 0x8D;
        p[n++] = uint8_t(0x80 | low << 3 | low);
        if (low == 4) p[n++] = 0x24;  // SIB: [r12 + disp32]
        std::memcpy(p + n, &disp, 4);
        n += 4;
        p[n++] = 0xC3;
    }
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

extern "C" uint32_t vicious_loader_tls_redirect(uintptr_t base, uint32_t size_of_image, uint32_t* tls_index_at,
                                                const uint32_t* code, size_t count, size_t* patched, uint32_t* step) {
    *patched = 0;
    const uint32_t index = *tls_index_at;
    title_index.store(index, std::memory_order_relaxed);
    if (index == 0) return 0;
    const uintptr_t block = vicious_loader_near_block(base, size_of_image, 4096);
    if (!block) {
        *step = 1;
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    uint8_t thunk_code[512];
    vicious_loader_tls_thunk_code(index, thunk_code);
    std::memcpy(reinterpret_cast<void*>(block), thunk_code, sizeof thunk_code);
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(block), 4096, PAGE_EXECUTE_READ, &old)) {
        *step = 3;
        return GetLastError();
    }
    namespace tp = vicious::loader::tlspass;
    struct Section {
        uint8_t* start;
        size_t len;
        uint32_t rva;
        DWORD protect;
        std::vector<size_t> leave, native;
        std::vector<tp::Rewrite> rewrites;
    };
    std::vector<Section> sections;
    for (size_t s = 0; s < count; ++s) {
        Section sec{reinterpret_cast<uint8_t*>(base + code[2 * s]), code[2 * s + 1], code[2 * s], 0, {}, {}, {}};
        if (!VirtualProtect(sec.start, sec.len, PAGE_EXECUTE_READWRITE, &sec.protect)) {
            const DWORD error = GetLastError();
            for (const Section& done : sections) VirtualProtect(done.start, done.len, done.protect, &old);
            *step = 2;
            return error;
        }
        sections.push_back(std::move(sec));
    }
    // Writable now, and no title code runs yet.
    const bool inline_on = on_unless_off("VICIOUS_TLS_INLINE");
    bool keep = on_unless_off("VICIOUS_TLS_KEEP_INDEX");
    const std::vector<tp::Function> fs = inline_on || keep ? tp::functions(base) : std::vector<tp::Function>{};
    tp::Counts counts;
    if (inline_on && !fs.empty())
        for (Section& sec : sections) tp::guards(sec.start, sec.len, sec.rva, index, fs, sec.leave, counts);
    std::string why = keep ? (fs.empty() ? "the image has no .pdata" : "") : "VICIOUS_TLS_KEEP_INDEX=0";
    keep = keep && !fs.empty();
    const uint32_t index_rva = uint32_t(reinterpret_cast<uintptr_t>(tls_index_at) - base);
    tp::Counts kept;
    for (Section& sec : sections) {
        if (!keep) break;
        keep = tp::keep_index(sec.start, sec.len, sec.rva, index_rva, fs, sec.leave, sec.native, sec.rewrites, kept, why);
    }
    if (keep) {
        counts.index_reads = kept.index_reads;
        counts.loads_native = kept.loads_native;
        counts.reads_rewritten = kept.reads_rewritten;
    }
    for (Section& sec : sections) {
        std::vector<size_t> skip = sec.leave;
        if (keep) {
            for (const tp::Rewrite& r : sec.rewrites) tp::apply(sec.start, r);
            skip.insert(skip.end(), sec.native.begin(), sec.native.end());
            std::sort(skip.begin(), skip.end());
        }
        *patched += patch_loads(sec.start, sec.len, reinterpret_cast<uintptr_t>(sec.start), block, skip);
        VirtualProtect(sec.start, sec.len, sec.protect, &old);
        FlushInstructionCache(GetCurrentProcess(), sec.start, sec.len);
    }
    // `.data` is writable. Kept, the index is the system's: every read of
    // it was followed to `[array + index*8]` reads made right for it.
    if (!keep) *tls_index_at = 0;
    vicious::loader::log(
        vicious::loader::Level::Info, "tls",
        "static TLS: index " + std::to_string(index) + "; " + std::to_string(*patched) + " loads made thunk calls; " +
            (inline_on ? std::to_string(counts.loads_inline) + " of " + std::to_string(counts.guards) +
                             " loads after a thread-local's first-use check put inline"
                       : std::string("loads after first-use checks left (VICIOUS_TLS_INLINE=0)")) +
            "; " +
            (keep ? "_tls_index kept (" + std::to_string(counts.index_reads) + " reads, each reaching only " +
                        "[array + index*8]): " + std::to_string(counts.loads_native) + " loads left plain, " +
                        std::to_string(counts.reads_rewritten) + " reads made [array]"
                  : "_tls_index set to 0, every other load a thunk call (" + why + ")") +
            " (VICIOUS_TLS_INLINE=0 / VICIOUS_TLS_KEEP_INDEX=0 are off)");
    return 0;
}
