// Names the faulting code when title code crashes (cpp\bridge\loader.h).
//
// A vectored handler sees every exception first, so it only prints the
// kinds that end a process (access violations and the like, and
// breakpoints: titles assert with `int3`, fatal without a debugger) as
// first-chance, since a handler may still take them (ntdll's loader does
// with its own probes). What nobody handles, of any kind (an uncaught C++
// exception too), is reported from the unhandled-exception filter
// (vicious_loader_report_unhandled, which the runtime calls ahead of the
// title's own) and appended to the crash log, with the title's last debug
// output, which often states the reason.
#include "loader/crash.h"

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <optional>
#include <string>

#include "bridge/loader.h"
#include "core/log.h"
#include "loader/console_insn.h"

namespace vicious::loader {

namespace {

// The file crash reports are appended to, besides being printed; set once.
std::atomic<const std::wstring*> log_file{nullptr};
// Whether the diagnostics build's TLS watch is on (its line at a title
// assertion).
std::atomic<bool> diagnostics{false};

// The modules that add lines to a crash report, in the order they asked.
constexpr size_t LINE_SOURCES_MOST = 8;
std::atomic<vicious_loader_crash_line_source> line_sources[LINE_SOURCES_MOST] = {};
std::atomic<size_t> line_sources_taken{0};

// The title's last lines of debug output, kept for crash reports.
std::mutex said_lock;
std::deque<std::string> said;
constexpr size_t kSaidLines = 8;

// The kept lines, one per report line; nothing if another thread holds them
// (it may be the one that faulted).
std::string title_output() {
    std::unique_lock<std::mutex> lock(said_lock, std::try_to_lock);
    if (!lock.owns_lock()) return {};
    std::string out;
    for (const std::string& line : said) out += "  title said: " + line + "\n";
    return out;
}

void append_to_log(std::string_view text) {
    const std::wstring* file = log_file.load(std::memory_order_acquire);
    if (!file) return;
    const long long now = static_cast<long long>(std::time(nullptr));
    FILE* f = nullptr;
    if (_wfopen_s(&f, file->c_str(), L"ab") != 0 || !f) return;
    std::fprintf(f, "unix time %lld, process %lu\n", now < 0 ? 0 : now, GetCurrentProcessId());
    std::fwrite(text.data(), 1, text.size(), f);
    std::fputc('\n', f);
    std::fclose(f);
}

std::string utf8(const wchar_t* text, int len) {
    if (len <= 0) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text, len, nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, len, out.data(), n, nullptr, nullptr);
    return out;
}

std::string hex(uint64_t value) {
    char text[24];
    std::snprintf(text, sizeof text, "0x%llx", static_cast<unsigned long long>(value));
    return text;
}

std::optional<std::string> module_of(uintptr_t address) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module))
        return std::nullopt;
    wchar_t path[260];
    const DWORD len = GetModuleFileNameW(module, path, 260);
    const std::string full = utf8(path, int(len));
    const size_t slash = full.rfind('\\');
    const std::string name = slash == std::string::npos ? full : full.substr(slash + 1);
    return name + "+" + hex(address - reinterpret_cast<uintptr_t>(module));
}

// What is at `address`, for an access violation there: nothing, memory
// reserved but never committed, a guard page, or the protection the access
// broke (with the module, for an image's pages). Each points at a different
// cause: a wild pointer, an allocation whose commit failed, a stack
// overrun, a write to code or constants.
std::string memory_at(uintptr_t address) {
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(address), &info, sizeof info) == 0)
        // Above the process's address space: Windows reports a
        // non-canonical address as all ones.
        return "outside the address space";
    if (info.State == MEM_FREE) return "nothing mapped there";
    if (info.State == MEM_RESERVE) return "reserved, never committed";
    if (info.Protect & PAGE_GUARD) return "a guard page";
    std::string protect;
    switch (info.Protect & 0xff) {
        case PAGE_NOACCESS: protect = "no access"; break;
        case PAGE_READONLY: protect = "read-only"; break;
        case PAGE_READWRITE: protect = "read-write"; break;
        case PAGE_WRITECOPY: protect = "copy-on-write"; break;
        case PAGE_EXECUTE: protect = "execute-only"; break;
        case PAGE_EXECUTE_READ: protect = "read-execute"; break;
        case PAGE_EXECUTE_READWRITE: protect = "read-write-execute"; break;
        case PAGE_EXECUTE_WRITECOPY: protect = "copy-on-write, executable"; break;
        default: protect = "protection " + hex(info.Protect);
    }
    if (info.Type == MEM_IMAGE)
        if (std::optional<std::string> module = module_of(address)) return protect + ", in " + *module;
    return protect;
}

// ---- the console CPU's instructions this one lacks ----

// `clwb m8` (`66 [rex] 0f ae /6`, a memory operand), which Intel CPUs
// before Ice Lake lack: its length, or 0 for any other instruction.
size_t clwb_len(const uint8_t code[15]) {
    const size_t at = (code[1] & 0xf0) == 0x40 ? 2 : 1;
    if (code[0] != 0x66 || code[at] != 0x0f || code[at + 1] != 0xae) return 0;
    const uint8_t modrm = code[at + 2];
    const uint8_t mode = modrm >> 6, rm = modrm & 7;
    if (mode == 3 || ((modrm >> 3) & 7) != 6) return 0;
    size_t len = at + 3;
    uint8_t base = rm;
    if (rm == 4) {
        base = code[len] & 7;
        len += 1;
    }
    if (mode == 0 && (rm == 5 || (rm == 4 && base == 5)))
        len += 4;
    else if (mode == 1)
        len += 1;
    else if (mode == 2)
        len += 4;
    return len;
}

// A `clwb` write-back loop as the title's compilers build it, one cache
// line a pass (`base` and `limit` any registers):
//
//   top: clwb [base]
//        add  base, 0x40
//        cmp  base, limit
//        jbe  top
//
// An exception costs about a microsecond and the title writes back whole
// buffers this way while it loads, so the loop is done in one: `clwb` has
// nothing to do on the PC, `base` ends past `limit` as the last pass
// leaves it.
struct ClwbLoop {
    uint8_t base, limit;
    // Bytes from `clwb` to the instruction after `jbe`.
    size_t len;
};

bool clwb_loop(const uint8_t* code, size_t n, ClwbLoop& out) {
    // clwb [base]: 66 [40|41] 0f ae, ModRM mod 00, reg 6, no SIB or displacement.
    if (n < 2) return false;
    uint8_t rex = 0;
    size_t at = 1;
    if (code[1] == 0x40 || code[1] == 0x41) {
        rex = code[1];
        at = 2;
    }
    if (code[0] != 0x66 || at + 2 > n || code[at] != 0x0f || code[at + 1] != 0xae) return false;
    if (at + 3 > n) return false;
    const uint8_t modrm = code[at + 2];
    const uint8_t rm = modrm & 7;
    if ((modrm >> 6) != 0 || ((modrm >> 3) & 7) != 6 || rm == 4 || rm == 5) return false;
    const uint8_t base = uint8_t(rm | ((rex & 1) << 3));
    // add base, 0x40: REX.W(+B) 83 /0 ib.
    const size_t add = at + 3;
    if (add + 4 > n || code[add] != (0x48 | (base >> 3)) || code[add + 1] != 0x83 ||
        code[add + 2] != (0xc0 | (base & 7)) || code[add + 3] != 0x40)
        return false;
    // cmp base, limit: REX.W 39 /r with base in r/m.
    const size_t cmp = add + 4;
    if (cmp + 3 > n) return false;
    const uint8_t cmp_rex = code[cmp], cmp_modrm = code[cmp + 2];
    if (cmp_rex < 0x48 || cmp_rex > 0x4f || code[cmp + 1] != 0x39) return false;
    if ((cmp_modrm >> 6) != 3 || ((cmp_modrm & 7) | ((cmp_rex & 1) << 3)) != base) return false;
    const uint8_t limit = uint8_t(((cmp_modrm >> 3) & 7) | ((cmp_rex & 4) << 1));
    // jbe top.
    const size_t jump = cmp + 3;
    const size_t len = jump + 2;
    if (jump >= n || code[jump] != 0x76) return false;
    if (jump + 1 >= n || int64_t(int8_t(code[jump + 1])) != -int64_t(len)) return false;
    if (limit == base) return false;
    out = {base, limit, len};
    return true;
}

// The general register numbered `n` as instructions encode it.
DWORD64& gpr(CONTEXT& c, uint8_t n) {
    switch (n & 15) {
        case 0: return c.Rax;
        case 1: return c.Rcx;
        case 2: return c.Rdx;
        case 3: return c.Rbx;
        case 4: return c.Rsp;
        case 5: return c.Rbp;
        case 6: return c.Rsi;
        case 7: return c.Rdi;
        case 8: return c.R8;
        case 9: return c.R9;
        case 10: return c.R10;
        case 11: return c.R11;
        case 12: return c.R12;
        case 13: return c.R13;
        case 14: return c.R14;
        default: return c.R15;
    }
}

// The status flags `cmp a, b` leaves (CF, PF, AF, ZF, SF, OF) as EFLAGS bits.
uint32_t cmp_flags(uint64_t a, uint64_t b) {
    const uint64_t r = a - b;
    return uint32_t(a < b) | (uint32_t(__popcnt(uint32_t(uint8_t(r))) % 2 == 0) << 2) |
           ((uint32_t((a ^ b ^ r) >> 4) & 1) << 4) | (uint32_t(r == 0) << 6) | (uint32_t(r >> 63) << 7) |
           (uint32_t(((a ^ b) & (a ^ r)) >> 63) << 11);
}
constexpr uint32_t kCmpFlags = 0x8d5;

// SSE4a's `extrq`/`insertq` (register forms, the only ones there are) on
// the saved XMM registers; the instruction's length, or 0.
size_t sse4a(const uint8_t* code, M128A* xmm) {
    const uint8_t prefix = code[0];
    uint8_t rex = 0;
    size_t at = 1;
    if ((code[1] & 0xf0) == 0x40) {
        rex = code[1];
        at = 2;
    }
    if ((prefix != 0x66 && prefix != 0xf2) || code[at] != 0x0f || (code[at + 1] != 0x78 && code[at + 1] != 0x79))
        return 0;
    const uint8_t modrm = code[at + 2];
    if ((modrm >> 6) != 3) return 0;
    const size_t dst = ((modrm >> 3) & 7) | ((rex & 4) << 1);
    const size_t src = (modrm & 7) | ((rex & 1) << 3);
    const bool immediate = code[at + 1] == 0x78;
    uint8_t length_field, index_field;
    size_t len;
    if (immediate) {
        length_field = code[at + 3];
        index_field = code[at + 4];
        len = at + 5;
    } else {
        // extrq reads its fields from src's low half, insertq from its high.
        const uint64_t f = prefix == 0x66 ? xmm[src].Low : uint64_t(xmm[src].High);
        length_field = uint8_t(f);
        index_field = uint8_t(f >> 8);
        len = at + 3;
    }
    const uint32_t n = length_field & 63, at_bit = index_field & 63;
    const uint32_t bits = n == 0 ? 64 : n;
    const uint64_t mask = bits == 64 ? ~0ull : (1ull << bits) - 1;
    if (prefix == 0x66) {
        // extrq: register form takes its fields from src, works on dst.
        if (immediate && ((modrm >> 3) & 7) != 0) return 0;
        const size_t target = immediate ? src : dst;
        xmm[target].Low = (xmm[target].Low >> at_bit) & mask;
    } else {
        const uint64_t value = (xmm[src].Low & mask) << at_bit;
        xmm[dst].Low = (xmm[dst].Low & ~(mask << at_bit)) | value;
    }
    return len;
}

// Console CPUs are Zen 2: titles use AMD-only instructions Intel CPUs
// lack. Does their job instead: `clzero` (`0f 01 fc`) zeroes the 64-byte
// line at `rax`; `monitorx`/`mwaitx` (`0f 01 fa`/`fb`) are wait hints, so
// a spin loop around them works with mwaitx as a yield.
bool emulate_amd_only(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD& record = *info->ExceptionRecord;
    CONTEXT& context = *info->ContextRecord;
    if (record.ExceptionCode != EXCEPTION_ILLEGAL_INSTRUCTION) return false;
    const uint8_t* code = reinterpret_cast<const uint8_t*>(context.Rip);
    if (code[0] == 0x0f && code[1] == 0x01 && code[2] == 0xfc) {
        std::memset(reinterpret_cast<void*>(context.Rax & ~DWORD64(63)), 0, 64);
    } else if (code[0] == 0x0f && code[1] == 0x01 && code[2] == 0xfa) {
    } else if (code[0] == 0x0f && code[1] == 0x01 && code[2] == 0xfb) {
        SwitchToThread();
    } else {
        // Only bytes inside the faulting instruction's page are read: the
        // next page may not be mapped.
        const size_t room = 0x1000 - (uintptr_t(context.Rip) & 0xfff);
        uint8_t bytes[32] = {};
        const size_t n = room < sizeof bytes ? room : sizeof bytes;
        std::memcpy(bytes, code, n);
        ClwbLoop pass;
        if (clwb_loop(bytes, n, pass)) {
            // A whole write-back loop in one exception (see ClwbLoop).
            const DWORD64 limit = gpr(context, pass.limit);
            DWORD64& base = gpr(context, pass.base);
            base = base <= limit ? base + ((limit - base) / 64 + 1) * 64 : base + 64;
            const uint32_t flags = cmp_flags(base, limit);
            context.EFlags = (context.EFlags & ~kCmpFlags) | flags;
            context.Rip += pass.len;
            return true;
        }
        if (n >= 15)
            if (const size_t len = clwb_len(bytes)) {
                // A write-back hint: the PC's memory is coherent, so it has
                // nothing to do.
                context.Rip += len;
                return true;
            }
        const size_t len = sse4a(code, context.FltSave.XmmRegisters);
        if (!len) return false;
        context.Rip += len;
        return true;
    }
    context.Rip += 3;
    return true;
}

// ---- reports ----

// The bytes at `at` as hex, as many as the longest x86 instruction (15),
// but none past the end of `at`'s page: the next page may not be mapped.
// For an instruction the CPU refused, they name it (`0f 01 fd` is
// `rdpru`), which the address alone does not.
std::string instruction_bytes(uintptr_t at) {
    const size_t room = 0x1000 - (at & 0xfff);
    const size_t n = room < 15 ? room : 15;
    std::string out;
    for (size_t i = 0; i < n; i++) {
        char b[4];
        std::snprintf(b, sizeof b, "%02x", reinterpret_cast<const uint8_t*>(at)[i]);
        if (i) out += ' ';
        out += b;
    }
    return out;
}

// MSVC's code for a C++ `throw`, and its magic first parameter.
constexpr DWORD kCppException = 0xE06D7363;
constexpr ULONG_PTR kCppMagic = 0x19930520;

// What a C++ throw threw: the decorated name of its type, then its value
// where that names the cause (an integer, e.g. an HRESULT; a standard
// exception's message). `p` are the parameters of a live MSVC throw.
std::string thrown(const ULONG_PTR* p) {
    // The throw's ThrowInfo, its RVAs relative to p[3]: catchable type
    // array at +12 (count, then type RVAs), each type's descriptor at +4,
    // whose decorated name starts at +16; the object is at p[1].
    auto rva = [](uintptr_t at) {
        uint32_t v;
        std::memcpy(&v, reinterpret_cast<const void*>(at), 4);
        return uintptr_t(v);
    };
    // A throw whose tables are missing or whose type count is out of reason
    // (at most 64) names nothing: the handler does not walk a broken array
    // while the process is already failing.
    if (p[0] != kCppMagic || p[2] == 0 || p[3] == 0) return "(no type)";
    const uintptr_t array = rva(p[2] + 12);
    if (array == 0) return "(no type)";
    const uintptr_t types = p[3] + array;
    const uintptr_t count = rva(types);
    if (count == 0 || count > 64) return "(no type)";
    auto name = [&](uintptr_t i) {
        const uintptr_t entry = rva(types + 4 + 4 * i);
        if (entry == 0) return std::string("?");
        const uintptr_t at = rva(p[3] + entry + 4);
        if (at == 0) return std::string("?");
        return std::string(reinterpret_cast<const char*>(p[3] + at + 16));
    };
    const std::string first = name(0);
    std::string value;
    if ((first == ".H" || first == ".I" || first == ".J" || first == ".K") && p[1] != 0) {
        char text[24];
        std::snprintf(text, sizeof text, " = 0x%08x", unsigned(rva(p[1])));
        value = text;
    } else {
        // std::exception keeps its message after the table pointer.
        for (uintptr_t i = 0; i < count; i++)
            if (name(i) == ".?AVexception@std@@") {
                if (p[1] == 0) break;
                const char* message = reinterpret_cast<const char* const*>(p[1])[1];
                if (message) value = std::string(": ") + message;
                break;
            }
    }
    return first + value;
}

struct Report {
    std::string text;
    void line(const std::string& l) {
        // Printed line by line (a fault while unwinding must not lose the
        // lines before it), and kept for the file.
        eprint(l + "\n");
        text += l;
        text += '\n';
    }
};

void crash_line(void* report, const char* text, size_t len) {
    static_cast<Report*>(report)->line(std::string(text, len));
}

void report(const char* what, const EXCEPTION_POINTERS* info, bool to_file) {
    // The log's pending lines first (bounded waits: the faulting thread may
    // hold the log's lock), so the report follows what led to it.
    vicious::core::log_flush();
    const EXCEPTION_RECORD& record = *info->ExceptionRecord;
    const CONTEXT& c = *info->ContextRecord;
    const DWORD code = record.ExceptionCode;
    const uintptr_t at = reinterpret_cast<uintptr_t>(record.ExceptionAddress);
    const ULONG_PTR* p = record.ExceptionInformation;
    std::string detail;
    if (code == EXCEPTION_ACCESS_VIOLATION) {
        const char* kind = p[0] == 0 ? "read" : p[0] == 1 ? "write" : "execute";
        detail = std::string(" (") + kind + " " + hex(p[1]) + ": " + memory_at(p[1]) + ")";
    } else if (code == kCppException && record.NumberParameters >= 4 && p[0] == kCppMagic) {
        detail = " (C++ " + thrown(p) + " thrown)";
    } else if (code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_PRIV_INSTRUCTION) {
        // The CPU refused the instruction at `at`, so it fetched it.
        detail = " (code " + instruction_bytes(at) + ")";
    }
    Report r;
    char head[32];
    std::snprintf(head, sizeof head, "0x%08x", unsigned(code));
    r.line(std::string("vicious: ") + what + " " + head + " at " + locate(at) + detail);
    r.line("  rax " + hex(c.Rax) + " rbx " + hex(c.Rbx) + " rcx " + hex(c.Rcx) + " rdx " + hex(c.Rdx) + " rsi " +
           hex(c.Rsi) + " rdi " + hex(c.Rdi) + " rsp " + hex(c.Rsp) + " rbp " + hex(c.Rbp));
    r.line("  r8 " + hex(c.R8) + " r9 " + hex(c.R9) + " r10 " + hex(c.R10) + " r11 " + hex(c.R11) + " r12 " +
           hex(c.R12) + " r13 " + hex(c.R13) + " r14 " + hex(c.R14) + " r15 " + hex(c.R15));
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    uint64_t frames[kMaxFrames];
    const size_t n = unwind_into(c, low, high, frames);
    for (size_t i = 0; i < n; i++) {
        char number[16];
        std::snprintf(number, sizeof number, "  #%-2zu ", i);
        r.line(number + locate(uintptr_t(frames[i])));
    }
    // A breakpoint is a title assertion. One of them fires on a pointer read
    // from the thread's static block (the texture-request job's lists at
    // +0x188 to +0x1C8): the words there say how wide the write that
    // spoiled it was.
    if (code == 0x80000003) {
        const uint32_t index = vicious_loader_title_tls_index();
        if (index != 0xFFFFFFFFu) {
            const uintptr_t array = uintptr_t(__readgsqword(0x58));
            const uintptr_t block = array ? reinterpret_cast<const uintptr_t*>(array)[index] : 0;
            if (block) {
                std::string words;
                for (uintptr_t w = 0x180; w < 0x1D0; w += 8) {
                    if (!words.empty()) words += ' ';
                    words += hex(*reinterpret_cast<const uint64_t*>(block + w));
                }
                r.line("  the title's thread-local block at " + hex(block) + ", +0x180 to +0x1c8: " + words);
                if (diagnostics.load(std::memory_order_relaxed)) {
                    char out[2048];
                    const size_t len = vicious_loader_tls_watch_at_assertion(block, out, sizeof out);
                    r.line(std::string(out, len));
                }
            }
        }
    }
    // Lines of registered modules (vicious_loader_crash_lines_add): counters
    // and recent events of guards that were on.
    for (size_t i = 0; i < std::min(line_sources_taken.load(std::memory_order_acquire), LINE_SOURCES_MOST); ++i) {
        if (const auto source = line_sources[i].load(std::memory_order_acquire)) source(crash_line, &r);
    }
    if (to_file) {
        const std::string out = title_output();
        eprint(out);
        r.text += out;
        append_to_log(r.text);
    }
}

// A write to address 0: how the title ends itself on purpose (its watchdog,
// 30 s after the frame loop stops).
bool writes_zero(const EXCEPTION_RECORD& r) {
    return r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2 &&
           r.ExceptionInformation[0] == 1 && r.ExceptionInformation[1] == 0;
}

// VICIOUS_STACKS_AT_KILL=1: at the first such write, every other thread's
// stack, to name what the frame loop was stuck in.
bool stacks_at_kill() {
    static const bool on = [] {
        char v[8]{};
        const DWORD n = GetEnvironmentVariableA("VICIOUS_STACKS_AT_KILL", v, sizeof v);
        return n == 1 && v[0] == '1';
    }();
    static std::atomic<bool> done{false};
    return on && !done.exchange(true, std::memory_order_relaxed);
}

LONG CALLBACK handler(EXCEPTION_POINTERS* info) {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    // An instruction of the console's CPU this one lacks: emulated, the
    // title goes on.
    if (code == EXCEPTION_ILLEGAL_INSTRUCTION) {
        const int32_t r = vicious::loader::console::emulate(*info->ContextRecord);
        if (r != 0) return r;
    }
    if (emulate_amd_only(info)) return EXCEPTION_CONTINUE_EXECUTION;
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_PRIV_INSTRUCTION:
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
        case EXCEPTION_STACK_OVERFLOW:
        case EXCEPTION_BREAKPOINT:
            report("first-chance exception", info, false);
            if (writes_zero(*info->ExceptionRecord) && stacks_at_kill()) vicious_loader_dump_stacks();
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI filter(EXCEPTION_POINTERS* info) {
    report("unhandled exception", info, true);
    return EXCEPTION_CONTINUE_SEARCH;
}

size_t give(const std::string& s, char* out, size_t room) {
    const size_t n = s.size() < room ? s.size() : room;
    std::memcpy(out, s.data(), n);
    return n;
}

}  // namespace

void eprint(std::string_view text) {
    std::fwrite(text.data(), 1, text.size(), stderr);
    std::fflush(stderr);
}

std::string locate(uintptr_t address) {
    if (std::optional<std::string> module = module_of(address)) return *module;
    return hex(address);
}

// Code without unwind data (our thunks, leaf functions) is taken to have
// its return address at rsp.
size_t unwind_into(const CONTEXT& from, uintptr_t low, uintptr_t high, uint64_t* frames) {
    // RtlVirtualUnwind writes the context with 16-byte aligned stores: a
    // copy of our own (CONTEXT is declared 16-byte aligned).
    CONTEXT c = from;
    size_t n = 0;
    frames[n++] = c.Rip;
    while (n < kMaxFrames) {
        // Stop where reading the stack would fault inside this handler.
        const uintptr_t rsp = uintptr_t(c.Rsp);
        if (rsp < low || rsp + 8 > high) break;
        DWORD64 image = 0;
        PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(c.Rip, &image, nullptr);
        if (!entry) {
            c.Rip = *reinterpret_cast<const DWORD64*>(rsp);
            c.Rsp += 8;
        } else {
            PVOID data = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, entry, &c, &data, &frame, nullptr);
        }
        if (c.Rip == 0) break;
        frames[n++] = c.Rip;
    }
    return n;
}

std::string return_addresses(const CONTEXT& context) {
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    uint64_t frames[kMaxFrames];
    const size_t n = unwind_into(context, low, high, frames);
    std::string out;
    for (size_t i = 1; i < n; i++) {
        if (i > 1) out += ' ';
        out += locate(uintptr_t(frames[i]));
    }
    return out;
}

void log_crash(std::string_view text) {
    const std::string all = std::string(text) + "\n" + title_output();
    eprint(all);
    append_to_log(all);
}

}  // namespace vicious::loader

using namespace vicious::loader;

extern "C" int32_t vicious_loader_crash_log_to(const uint16_t* path, size_t len) {
    auto* file = new std::wstring(reinterpret_cast<const wchar_t*>(path), len);
    const std::wstring* none = nullptr;
    if (log_file.compare_exchange_strong(none, file, std::memory_order_acq_rel)) return 1;
    delete file;
    return 0;
}

extern "C" void vicious_loader_log_crash(const char* text, size_t len) { log_crash(std::string_view(text, len)); }

extern "C" void vicious_loader_note_title_output(const char* text, size_t len) {
    if (len == 0) return;
    std::lock_guard<std::mutex> lock(said_lock);
    if (said.size() == kSaidLines) said.pop_front();
    said.emplace_back(text, len);
}

extern "C" void vicious_loader_report_crashes(int32_t with_tls_watch) {
    // Handlers that only read the exception they are given; the title's own
    // filter, once it sets one, takes the place of ours and calls
    // vicious_loader_report_unhandled first.
    AddVectoredExceptionHandler(0, handler);
    SetUnhandledExceptionFilter(filter);
    if (with_tls_watch) {
        diagnostics.store(true, std::memory_order_relaxed);
        vicious_loader_tls_watch_install();
    }
}

extern "C" void vicious_loader_report_unhandled(const void* info) {
    report("unhandled exception", static_cast<const EXCEPTION_POINTERS*>(info), true);
}

extern "C" size_t vicious_loader_locate(uintptr_t pc, char* out, size_t room) { return give(locate(pc), out, room); }

extern "C" size_t vicious_loader_memory_at(uintptr_t address, char* out, size_t room) {
    return give(memory_at(address), out, room);
}

extern "C" size_t vicious_loader_clwb_len(const uint8_t code[15]) { return clwb_len(code); }

extern "C" int32_t vicious_loader_clwb_loop(const uint8_t* code, size_t len, uint8_t* base, uint8_t* limit,
                                            size_t* out_len) {
    ClwbLoop pass;
    if (!clwb_loop(code, len, pass)) return 0;
    *base = pass.base;
    *limit = pass.limit;
    *out_len = pass.len;
    return 1;
}

extern "C" uint32_t vicious_loader_cmp_flags(uint64_t a, uint64_t b) { return cmp_flags(a, b); }

extern "C" size_t vicious_loader_sse4a(const uint8_t* code, void* xmm) {
    return sse4a(code, static_cast<M128A*>(xmm));
}

extern "C" void vicious_loader_crash_lines_add(vicious_loader_crash_line_source source) {
    using namespace vicious::loader;
    const size_t i = line_sources_taken.fetch_add(1, std::memory_order_acq_rel);
    if (i < LINE_SOURCES_MOST) line_sources[i].store(source, std::memory_order_release);
}
