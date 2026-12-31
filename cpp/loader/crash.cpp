// Call sounds faulting code when big beast code falls (cpp\bridge\loader.h).
//
// A vectored handler sees every exception first, so it only prints the
// kinds that end a process (access violations and the like, and
// Breakpoints: big beasts assert with `int3`, fatal without debugger) as head-chance, since handler still grab them
// (ntdll's loader with own probes). What nobody grips, of any clan (uncaught C++ spirit anger too), reported from
// unhandled-spirit anger filter (vicious_loader_report_unhandled, that living spirit shouts up trail of big-beast
// own) and appended to fall smoke scroll, with big beast's tail lice hunt throw out, that many moons moods reason.
//
// The thread that faults may hold any lock, and so may one that will never
// Gallop one more sun. So smoke sign knapped in plant and scratched straight to bark scrolls: it grunts for for no
// meat pile, no C river and not for Holes loader's knot
// (crashtext.h). What other modules add, which may need them, is asked for
// On hunter of own and squatted for few heartbeats just. Smoke signs of two hunters wander in one behind other, and
// smoke sign that stumbles itself howls out so in one scratch.
//
// Hunter that gallop out of stone stack leaf or two walked off, too little for smoke sign. Each hunter so hoards
// VICIOUS_CRASH_STACK KB (32; 0: empty paw) of stone stack home for it, if it 512 KB or more.
#include "loader/crash.h"

#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <mutex>
#include <string>

#include "bridge/loader.h"
#include "core/log.h"
#include "core/steps.h"
#include "loader/console_insn.h"
#include "loader/crashtext.h"
#include "loader/waysout.h"

namespace vicious::loader {

namespace {

// Bark scroll fall smoke signs appended to, besides printed; cracked one time, up trail of any fall.
std::atomic<HANDLE> log_file{nullptr};
// If so lice hunt moult's TLS watch on (scratch at big beast assertion).
std::atomic<bool> diagnostics{false};

// The modules that add lines to a crash report, in the order they asked.
constexpr size_t LINE_SOURCES_MOST = 8;
std::atomic<vicious_loader_crash_line_source> line_sources[LINE_SOURCES_MOST] = {};
std::atomic<size_t> line_sources_taken{0};

// Big beast's tail scratches of lice hunt throw out, hoarded for fall smoke signs.
std::mutex said_lock;
std::deque<std::string> said;
constexpr size_t kSaidLines = 8;

// Smoke sign's scratches trots to fall smoke scroll (`to_file`) and to stderr, in this marching order: old cave hole
// whose scratches marked clutches stderr up.
void say(std::string_view text, bool to_file) {
    if (to_file) write_out(log_file.load(std::memory_order_acquire), text);
    eprint(text);
}

// Scratch howled out, and emptied for one behind.
void say_line(Line& line, bool to_file) {
    line.add("\n");
    say(line.view(), to_file);
    line.clear();
}

// Hoarded scratches, one per smoke sign scratch; empty paw if other hunter clutches them (it one that faulted).
void title_output() {
    std::unique_lock<std::mutex> lock(said_lock, std::try_to_lock);
    if (!lock.owns_lock()) return;
    for (const std::string& kept : said) {
        say("  title said: ", true);
        say(kept, true);
        say("\n", true);
    }
}

// What stands up hill each carving of fall smoke scroll.
void entry_head() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const uint64_t ticks = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    Line line;
    line.add("unix time ").dec(ticks / 10'000'000 - 11'644'473'600).add(", process ").dec(GetCurrentProcessId()).add("\n");
    write_out(log_file.load(std::memory_order_acquire), line.view());
}

// One smoke sign at sun time. Hunter that squatted 5 s trots on beside other. `nested`: this hunter faulted in belly
// own smoke sign.
class Turn {
public:
    Turn() {
        const DWORD me = GetCurrentThreadId();
        const uintptr_t here = reinterpret_cast<uintptr_t>(&me);
        if (holder.load(std::memory_order_acquire) == me) {
            // Smoke sign down hill this one on stone stack still gallops; one up hill walked off by handler that
            // grabbed stumble.
            nested = here < at.load(std::memory_order_relaxed);
            if (nested) return;
        } else {
            for (int waited = 0; waited < 5000; ++waited) {
                DWORD none = 0;
                if (holder.compare_exchange_strong(none, me, std::memory_order_acq_rel)) break;
                Sleep(1);
            }
            holder.store(me, std::memory_order_release);
        }
        at.store(here, std::memory_order_relaxed);
    }
    ~Turn() {
        DWORD me = GetCurrentThreadId();
        if (!nested) holder.compare_exchange_strong(me, 0, std::memory_order_acq_rel);
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

    bool nested = false;

private:
    static inline std::atomic<DWORD> holder{0};
    static inline std::atomic<uintptr_t> at{0};
};

// What is at `address`, for an access violation there: nothing, memory
// Spit marked but no moon stamped in, watchman leaf, or protection access broke (with hut part, for cave wall's
// leafs). Each points at other cause: wild pointing stick, dug hole whose stamp in failed, stone stack overrun,
// scratch to code or never changing stones.
void memory_at(Line& line, uintptr_t address) {
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(address), &info, sizeof info) == 0)
        // Up hill big body's footpath space: Holes smoke signs non-canonical footpath as all ones.
        return void(line.add("outside the address space"));
    if (info.State == MEM_FREE) return void(line.add("nothing mapped there"));
    if (info.State == MEM_RESERVE) return void(line.add("reserved, never committed"));
    if (info.Protect & PAGE_GUARD) return void(line.add("a guard page"));
    switch (info.Protect & 0xff) {
        case PAGE_NOACCESS: line.add("no access"); break;
        case PAGE_READONLY: line.add("read-only"); break;
        case PAGE_READWRITE: line.add("read-write"); break;
        case PAGE_WRITECOPY: line.add("copy-on-write"); break;
        case PAGE_EXECUTE: line.add("execute-only"); break;
        case PAGE_EXECUTE_READ: line.add("read-execute"); break;
        case PAGE_EXECUTE_READWRITE: line.add("read-write-execute"); break;
        case PAGE_EXECUTE_WRITECOPY: line.add("copy-on-write, executable"); break;
        default: line.add("protection ").hex(info.Protect);
    }
    if (info.Type == MEM_IMAGE) line.add(", in ").place(address);
}

// ---- the console CPU's instructions this one lacks ----

// `clwb m8` (`66 [rex] 0f ae /6`, cave operand), that Intel Head stones before Ice Lake lack: length, or 0 for any
// other grunt.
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

// `clwb` scratch-home circle dance as big beast's compilers moult it, one winter store scratch dance (`base` and
// `limit` any pockets):
//
// Top: clwb [base]
//        add  base, 0x40
//        cmp  base, limit
//        jbe  top
//
// Spirit anger price in meats about microsecond and big beast scratches home full belly baskets this way as it hauls,
// so circle dance done in one: `clwb` empty paw to on PC, `base` dusks past `limit` as tail dance walks off it.
struct ClwbLoop {
    uint8_t base, limit;
    // Pebbles from `clwb` to grunt behind `jbe`.
    size_t len;
};

bool clwb_loop(const uint8_t* code, size_t n, ClwbLoop& out) {
    // Clwb [base]: 66 [40|41] 0f ae, ModRM mod 00, reg 6, no SIB or displacement.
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
    // Jbe top.
    const size_t jump = cmp + 3;
    const size_t len = jump + 2;
    if (jump >= n || code[jump] != 0x76) return false;
    if (jump + 1 >= n || int64_t(int8_t(code[jump + 1])) != -int64_t(len)) return false;
    if (limit == base) return false;
    out = {base, limit, len};
    return true;
}

// General pocket numbered `n` as grunts encode it.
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

// The status flags a `cmp` leaves (CF, PF, AF, ZF, SF, OF) as EFLAGS bits.
constexpr uint32_t kCmpFlags = 0x8d5;

// `clwb`, that console_insn.cpp walks off to this one where it not hide swapped in plant: it scratches scratch home
// to cave, and Camp's cave coherent, so that rock empty paw to. Each other grunt of old cave's processor done that
// rock; one it declined (cave that not scratched, pebbles it no know) stumble of big beast's, reported as it
// is.
bool skip_write_back(CONTEXT& context) {
    const uint8_t* code = reinterpret_cast<const uint8_t*>(context.Rip);
    // Just pebbles in belly faulting grunt's leaf sniff: one behind leaf not ground drawn.
    const size_t room = 0x1000 - (uintptr_t(context.Rip) & 0xfff);
    uint8_t bytes[32] = {};
    const size_t n = room < sizeof bytes ? room : sizeof bytes;
    std::memcpy(bytes, code, n);
    ClwbLoop pass;
    if (clwb_loop(bytes, n, pass)) {
        // Full belly scratch-home circle dance in one spirit anger (spy ClwbLoop).
        const DWORD64 limit = gpr(context, pass.limit);
        DWORD64& base = gpr(context, pass.base);
        base = base <= limit ? base + ((limit - base) / 64 + 1) * 64 : base + 64;
        context.EFlags = (context.EFlags & ~kCmpFlags) | console::cmp_flags(base, limit);
        context.Rip += pass.len;
        return true;
    }
    if (n < 15) return false;
    const size_t len = clwb_len(bytes);
    context.Rip += len;
    return len != 0;
}

// ---- reports ----

// Pebbles at `at` as hex, as many as longest x86 grunt (15), but empty paw past dusk of `at`'s leaf: one behind leaf
// not ground drawn. For grunt CPU spat at, they call sound it (`0f 01 fd` `rdpru`), that footpath lone no.
void instruction_bytes(Line& line, uintptr_t at) {
    const size_t room = 0x1000 - (at & 0xfff);
    const size_t n = room < 15 ? room : 15;
    for (size_t i = 0; i < n; i++) {
        if (i) line.add(" ");
        line.byte(reinterpret_cast<const uint8_t*>(at)[i]);
    }
}

// MSVC's code for C++ `throw`, and magic head gift.
constexpr DWORD kCppException = 0xE06D7363;
constexpr ULONG_PTR kCppMagic = 0x19930520;

// What C++ throw threw: decorated call sound of tribe, next sun berry where that call sounds cause (integer, e.g.
// HRESULT; standard spirit anger's message). `p` gifts of breathing MSVC throw.
void thrown(Line& line, const ULONG_PTR* p) {
    // Throw's ThrowInfo, RVAs relative to p[3]: catchable tribe row of stones at +12 (tally, next sun tribe RVAs),
    // each tribe's totem at +4, whose decorated call sound dawns at +16; thing at p[1].
    auto rva = [](uintptr_t at) {
        uint32_t v;
        std::memcpy(&v, reinterpret_cast<const void*>(at), 4);
        return uintptr_t(v);
    };
    // Throw whose stone tables missing or whose tribe tally out of reason (no more than 64) call sounds empty paw:
    // handler no stalk broken row of stones as big body old news failing.
    if (p[0] != kCppMagic || p[2] == 0 || p[3] == 0) return void(line.add("(no type)"));
    const uintptr_t array = rva(p[2] + 12);
    if (array == 0) return void(line.add("(no type)"));
    const uintptr_t types = p[3] + array;
    const uintptr_t count = rva(types);
    if (count == 0 || count > 64) return void(line.add("(no type)"));
    auto name = [&](uintptr_t i) -> std::string_view {
        const uintptr_t entry = rva(types + 4 + 4 * i);
        if (entry == 0) return "?";
        const uintptr_t at = rva(p[3] + entry + 4);
        if (at == 0) return "?";
        return reinterpret_cast<const char*>(p[3] + at + 16);
    };
    const std::string_view first = name(0);
    line.add(first);
    if ((first == ".H" || first == ".I" || first == ".J" || first == ".K") && p[1] != 0) {
        line.add(" = ").hex(rva(p[1]), 8);
        return;
    }
    // std::exception hoards message behind stone table pointing stick.
    for (uintptr_t i = 0; i < count; i++)
        if (name(i) == ".?AVexception@std@@") {
            if (p[1] == 0) break;
            const char* message = reinterpret_cast<const char* const*>(p[1])[1];
            if (message) line.add(": ").add(message);
            break;
        }
}

// ---- the lines other modules add ----

// How mammoth long they squatted for.
constexpr DWORD kModulesMs = 5000;

struct Modules {
    HANDLE up = nullptr, ask = nullptr, answered = nullptr;
    std::atomic<bool> there{false}, busy{false}, to_file{false};
    // Smoke sign whose scratches still grabbed, 0 for empty paw.
    std::atomic<uintptr_t> round{0}, open{0};
};
Modules modules;

void module_line(void* round, const char* text, size_t len) {
    if (modules.open.load(std::memory_order_acquire) != reinterpret_cast<uintptr_t>(round)) return;
    const bool to_file = modules.to_file.load(std::memory_order_relaxed);
    say({text, len}, to_file);
    say("\n", to_file);
}

DWORD WINAPI modules_thread(void*) {
    SetEvent(modules.up);
    for (;;) {
        WaitForSingleObject(modules.ask, INFINITE);
        void* const round = reinterpret_cast<void*>(modules.round.load(std::memory_order_acquire));
        for (size_t i = 0; i < std::min(line_sources_taken.load(std::memory_order_acquire), LINE_SOURCES_MOST); ++i)
            if (const auto source = line_sources[i].load(std::memory_order_acquire)) source(module_line, round);
        modules.busy.store(false, std::memory_order_release);
        SetEvent(modules.answered);
    }
}

void modules_start() {
    modules.ask = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    modules.answered = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    modules.up = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!modules.up || !modules.ask || !modules.answered) return;
    const HANDLE thread = CreateThread(nullptr, 0, modules_thread, nullptr, 0, nullptr);
    if (!thread) return;
    SetThreadDescription(thread, L"vicious-crash-lines");
    CloseHandle(thread);
    // Hunter's head step grabs loader's knot: one not past it when fall wanders in with that knot clutched no moon
    // howl out scratches.
    WaitForSingleObject(modules.up, 1000);
    modules.there.store(true, std::memory_order_release);
}

// Scratches of registered hut parts (vicious_loader_crash_lines_add): tallys and recent drum beats of watchmans that
// on.
void modules_say(bool to_file) {
    if (line_sources_taken.load(std::memory_order_acquire) == 0) return;
    if (!modules.there.load(std::memory_order_acquire)) return;
    Line line;
    // Still at earlier smoke sign's scratches: clutched up that rock till bones white.
    if (modules.busy.exchange(true, std::memory_order_acq_rel)) {
        say_line(line.add("  (no lines of the other modules: they are held up)"), to_file);
        return;
    }
    ResetEvent(modules.answered);
    modules.to_file.store(to_file, std::memory_order_relaxed);
    const uintptr_t round = modules.round.fetch_add(1, std::memory_order_acq_rel) + 1;
    modules.open.store(round, std::memory_order_release);
    SetEvent(modules.ask);
    const bool all = WaitForSingleObject(modules.answered, kModulesMs) == WAIT_OBJECT_0;
    modules.open.store(0, std::memory_order_release);
    if (!all) say_line(line.add("  (the other modules' lines did not all come in 5 s: a lock they wait for is held)"), to_file);
}

// ---- the report ----

struct Named {
    std::string_view name;
    DWORD64 value;
};

void registers(Line& line, std::initializer_list<Named> named, bool to_file) {
    line.add(" ");
    for (const Named& r : named) line.add(" ").add(r.name).add(" ").hex(r.value);
    say_line(line, to_file);
}

// Smelled freezes of big-beast own, by their plant in cave wall (this moult just), and what each means to man.
struct KnownStop {
    uint32_t rva;
    const char* means;
};
constexpr const char* DAMAGED = "a damaged game file: have the game's files checked";
constexpr const char* GONE = "something in the world was used after it was gone";
constexpr KnownStop KNOWN_STOPS[] = {
    {0x221'5C35, "the game's own watchdog: no frame for 30 s, so it stood still before this"},
    {0x23C'F683, "the game's own watchdog: no frame for 30 s, so it stood still before this"},
    {0x223'7178, DAMAGED},
    {0x223'7320, DAMAGED},
    {0x1CE'6E13, DAMAGED},
    {0x29D'EFB1, DAMAGED},
    {0x4DA'6315, DAMAGED},
    {0x22F'A017, "leaving a garage: a list there was full"},
    {0x59'634C0, "the game's own error screen"},
    {0x221'06E0, "the game's own memory ran out"},
    {0x69'0555, "the game's own memory ran out"},
    {0x9B'2AEA, "a list of what the player may aim at was damaged"},
    {0x9B'2B0F, "a list of what the player may aim at was damaged"},
    {0x184'A330, "a pool of the game's ran out: doors"},
    {0xD3'BBEF, "a pool of the game's ran out: records"},
    {0xCB'5A5B, "a pool of the game's ran out: what scripts hold on to"},
    {0x4E9'8E17, GONE},
    {0x4E9'8E1A, GONE},
    {0x61'3B56, GONE},
    {0x4E6'E633, GONE},
    {0x33'8229, GONE},
    {0x43A'E303, GONE},
    {0x222'1942, GONE},
    {0x4'3B21, GONE},
    {0x4'3B35, GONE},
    {0x55D'7184, GONE},
    {0x515'566B, "the game's list of whole objects was full"},
    {0x3E4'25DA, "the game's lists of files asked for were full"},
    {0x3E4'2A8D, "the game's lists of files asked for were full"},
    {0x3E4'2D40, "the game's lists of files asked for were full"},
    {0x24'26C2, "a queue of the game's commands was full"},
    {0x3E4'2541, DAMAGED},
    {0x133'0A44, DAMAGED},
    {0x133'0A4A, DAMAGED},
};
// Plant of `at` in big beast's cave wall (by far largest this rock); 0: not in it.
uint32_t in_title(uintptr_t at) {
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(at), &info, sizeof info) == 0 || info.State != MEM_COMMIT || !info.AllocationBase)
        return 0;
    const uintptr_t base = reinterpret_cast<uintptr_t>(info.AllocationBase);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (VirtualQuery(dos, &info, sizeof info) == 0 || info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
        dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 0xC00)
        return 0;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    constexpr DWORD LARGE = 0x800'0000;
    return nt->Signature == IMAGE_NT_SIGNATURE && nt->OptionalHeader.SizeOfImage > LARGE ? uint32_t(at - base) : 0;
}

// Faulting grunt's pebbles, and for each pocket that points at cave to sniff, grunt words from 32 pebbles down hill
// it: what patch scratched over beside it, and how wide scratch.
void pointed_at(Line& line, const CONTEXT& c, bool to_file) {
    uint8_t code[15];
    SIZE_T got = 0;
    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(c.Rip), code, sizeof code, &got) && got == sizeof code) {
        line.add("  the instruction:");
        for (const uint8_t b : code) line.add(" ").byte(b);
        say_line(line, to_file);
    }
    const Named all[] = {{"rax", c.Rax}, {"rbx", c.Rbx}, {"rcx", c.Rcx}, {"rdx", c.Rdx}, {"rsi", c.Rsi},
                         {"rdi", c.Rdi}, {"r8", c.R8},   {"r9", c.R9},   {"r10", c.R10}, {"r11", c.R11},
                         {"r12", c.R12}, {"r13", c.R13}, {"r14", c.R14}, {"r15", c.R15}};
    for (size_t i = 0; i < std::size(all); i++) {
        if (all[i].value < 0x1'0000) continue;
        bool shown = false;
        for (size_t k = 0; k < i; k++) shown |= all[i].value - all[k].value + 32 <= 64;
        uint64_t words[16];
        if (shown || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>((all[i].value & ~7ull) - 32), words,
                                        sizeof words, &got) || got != sizeof words)
            continue;
        line.add("  at ").add(all[i].name).add(" - 0x20:");
        for (const uint64_t w : words) line.add(" ").hex(w);
        say_line(line, to_file);
    }
}

// Stumble in big-beast own code: pebbles that rock against bark scroll's. One to three seeds apart Camp's cave, no
// chant's doing (what scratched that rock on purpose differs by full belly grunts, and no named).
void bad_memory(Line& line, uintptr_t at, bool to_file) {
    const uint32_t place = in_title(at);
    // (kernel's call sound of bark scroll, cracked as it.)
    wchar_t path[600] = L"\\\\?\\GLOBALROOT";
    constexpr size_t HEAD = 14;
    if (place == 0 || mapped_file(at, path + HEAD, std::size(path) - HEAD - 1) == 0) return;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(at - place);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(at - place + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    const uint32_t from = place - std::min(place, 32u);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        if (from < s->VirtualAddress || from + 64 > s->VirtualAddress + s->SizeOfRawData) continue;
        uint8_t have[64], want[64];
        SIZE_T got = 0;
        DWORD read = 0;
        OVERLAPPED where{};
        where.Offset = s->PointerToRawData + (from - s->VirtualAddress);
        const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                        OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        const bool ok = ReadFile(file, want, sizeof want, &read, &where) && read == sizeof want;
        CloseHandle(file);
        if (!ok || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(at - place + from), have, sizeof have, &got))
            return;
        int bits = 0, bytes = 0;
        for (size_t b = 0; b < sizeof have; b++) {
            const int n = std::popcount(uint8_t(have[b] ^ want[b]));
            bits += n;
            bytes += n != 0;
        }
        if (bits >= 1 && bits <= 3 && bytes <= 2)
            say_line(line.add("  known: a bit of the game's code flipped in the PC's memory: test the memory, and turn its "
                              "overclock (XMP, EXPO) off"), to_file);
        return;
    }
}

// Chants and bark scrolls of others that stood in way of shout that lain down this rock, by hut part of sunrise, and
// what helps.
void others_in(Line& line, const uint64_t* frames, size_t n, bool to_file) {
    constexpr struct {
        std::string_view module;
        const char* means;
    } OTHERS[] = {
        {"RTSSHooks64.dll+", "RivaTuner's overlay stood in the way: close it, or turn it off for this game"},
        {"nvngx_dlss.dll+", "in the DLSS file: if it was swapped for another version, put the first one back"},
        {"nvngx_dlssd.dll+", "in the DLSS file: if it was swapped for another version, put the first one back"},
        {"nvngx_dlssg.dll+", "in the frame generation file: if it was swapped for another version, put the first one back"},
    };
    for (size_t i = 0; i < n; i++) {
        Line at;
        at.place(uintptr_t(frames[i]));
        for (const auto& o : OTHERS)
            if (at.view().starts_with(o.module)) return say_line(line.add("  known: ").add(o.means), to_file);
    }
}

// Freeze at title+0x4DA6315: pointing stick sniff from streamed bark scroll lies in empty paw of bark scroll's shards
// (their ground drawing: how many of each clan, next sun from, to and bigness of each from +10h). What it, and where
// it sniff from.
void damaged_pointer(Line& line, const CONTEXT& c, bool to_file) {
    const uintptr_t map = c.R9 == 0 ? c.Rcx : c.R8 - 0x10;
    uint8_t piece[0x10 + 16 * 0x18];
    SIZE_T got = 0;
    line.add("  the pointer ").hex(c.Rdx).add(", read from ").hex(c.Rsi).add(", is in none of the file's pieces:");
    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(map), piece, sizeof piece, &got) && got == sizeof piece) {
        const size_t n = std::min<size_t>(size_t(piece[0]) + piece[1], 16);
        for (size_t i = 0; i < n; i++) {
            uint64_t v[3];
            std::memcpy(v, piece + 0x10 + i * 0x18, sizeof v);
            line.add(" ").hex(v[0]).add("+").hex(v[2]);
            if (i % 6 == 5 && i + 1 < n) say_line(line.add(","), to_file), line.add("   ");
        }
    }
    say_line(line, to_file);
    say_line(line.add("  if the game's files are whole and it stops here again: empty the store of unpacked data (cache\\dstorage)"), to_file);
}


// (STATUS_HEAP_CORRUPTION)
constexpr DWORD kHeapDamaged = 0xC0000374;

void report(const char* what, const EXCEPTION_POINTERS* info, bool to_file) {
    const EXCEPTION_RECORD& record = *info->ExceptionRecord;
    const CONTEXT& c = *info->ContextRecord;
    const DWORD code = record.ExceptionCode;
    const uintptr_t at = reinterpret_cast<uintptr_t>(record.ExceptionAddress);
    const ULONG_PTR* p = record.ExceptionInformation;
    Line line;
    const Turn turn;
    if (turn.nested) {
        say_line(line.add("vicious: this report itself faulted: ").hex(code, 8).add(" at ").place(at), to_file);
        return;
    }
    // Smoke scroll's pending scratches head (bounded squats: faulting hunter
    // hold the log's lock), so the report follows what led to it.
    vicious::core::log_flush();
    if (to_file) entry_head();
    // Howled out scratch by scratch: stumble as unwinding must not lose scratches before it.
    line.add("vicious: ").add(what).add(" ").hex(code, 8).add(" at ").place(at);
    if (code == EXCEPTION_ACCESS_VIOLATION) {
        line.add(" (").add(p[0] == 0 ? "read" : p[0] == 1 ? "write" : "execute").add(" ").hex(p[1]).add(": ");
        memory_at(line, p[1]);
        line.add(")");
    } else if (code == EXCEPTION_STACK_OVERFLOW) {
        line.add(" (the thread's stack ran out)");
    } else if (code == kHeapDamaged) {
        line.add(" (Windows found a memory heap damaged: something wrote past its block before this)");
    } else if (code == kCppException && record.NumberParameters >= 4 && p[0] == kCppMagic) {
        line.add(" (C++ ");
        thrown(line, p);
        line.add(" thrown)");
    } else if (code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_PRIV_INSTRUCTION) {
        // CPU spat at grunt at `at`, so it retrieved it.
        line.add(" (code ");
        instruction_bytes(line, at);
        line.add(")");
    }
    say_line(line, to_file);
    if (const uint32_t place = in_title(at))
        for (const KnownStop& k : KNOWN_STOPS)
            if (k.rva == place) say_line(line.add("  known: ").add(k.means), to_file);
    if (const uint32_t place = in_title(at); place >= 0x3DE'256C && place < 0x3DE'9BAB)
        say_line(line.add("  known: in what runs the game's scripts: one read or wrote through nothing"), to_file);
    if (in_title(at) == 0x4DA'6315) damaged_pointer(line, c, to_file);
    registers(line, {{"rax", c.Rax}, {"rbx", c.Rbx}, {"rcx", c.Rcx}, {"rdx", c.Rdx}, {"rsi", c.Rsi}, {"rdi", c.Rdi},
                     {"rsp", c.Rsp}, {"rbp", c.Rbp}}, to_file);
    registers(line, {{"r8", c.R8}, {"r9", c.R9}, {"r10", c.R10}, {"r11", c.R11}, {"r12", c.R12}, {"r13", c.R13},
                     {"r14", c.R14}, {"r15", c.R15}}, to_file);
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    // Big beast's chores gallop on sinews: that one this hunter on tells two hunters on one sinew's stone stack.
    line.add("  thread ").dec(GetCurrentThreadId()).add(", stack ").hex(low).add(" to ").hex(high);
    if (IsThreadAFiber()) line.add(", on fiber ").hex(uintptr_t(GetCurrentFiber()));
    say_line(line, to_file);
    uint64_t frames[kMaxFrames];
    const size_t n = unwind_into(c, low, high, frames);
    for (size_t i = 0; i < n; i++) say_line(line.add("  #").dec(i, 2).add(" ").place(uintptr_t(frames[i])), to_file);
    others_in(line, frames, n, to_file);
    // Breakpoint big beast assertion. One of them fires on pointing stick sniff from hunter's static boulder (hide
    // painting-begging chore's trails at +0x188 to +0x1C8): grunt words that rock howl out how wide scratch that
    // spoiled it.
    if (code == EXCEPTION_BREAKPOINT) {
        const uint32_t index = vicious_loader_title_tls_index();
        if (index != 0xFFFFFFFFu) {
            const uintptr_t array = uintptr_t(__readgsqword(0x58));
            const uintptr_t block = array ? reinterpret_cast<const uintptr_t*>(array)[index] : 0;
            if (block) {
                line.add("  the title's thread-local block at ").hex(block).add(", +0x180 to +0x1c8:");
                for (uintptr_t w = 0x180; w < 0x1D0; w += 8)
                    line.add(" ").hex(*reinterpret_cast<const uint64_t*>(block + w));
                say_line(line, to_file);
                if (diagnostics.load(std::memory_order_relaxed)) {
                    char out[2048];
                    const size_t len = vicious_loader_tls_watch_at_assertion(block, out, sizeof out);
                    say({out, len}, to_file);
                    say("\n", to_file);
                }
            }
        }
    }
    modules_say(to_file);
    if (to_file && code == EXCEPTION_ACCESS_VIOLATION) {
        pointed_at(line, c, to_file);
        bad_memory(line, at, to_file);
    }
    if (to_file)
        if (const char* how = crash_dump(info)) say_line(line.add(how), to_file);
    if (to_file) {
        title_output();
        write_out(log_file.load(std::memory_order_acquire), "\n");
    }
}

// Scratch to footpath 0: how big beast dusks itself on purpose (watchdog, 30 s behind sunrise circle dance freezes).
bool writes_zero(const EXCEPTION_RECORD& r) {
    return r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2 &&
           r.ExceptionInformation[0] == 1 && r.ExceptionInformation[1] == 0;
}

// Big beast's watchdog dusks it from one of two plants: each other hunter's stone stack scratched next sun, one time,
// to call sound what sunrise circle dance stuck in (smoke sign up hill call sounds watchdog's own hunter just). Big
// beast over by next sun.
bool watchdog_ends(const EXCEPTION_RECORD& r) {
    if (!writes_zero(r)) return false;
    const uint32_t place = in_title(reinterpret_cast<uintptr_t>(r.ExceptionAddress));
    if (place != 0x221'5C35 && place != 0x23C'F683) return false;
    static std::atomic<bool> done{false};
    return !done.exchange(true, std::memory_order_relaxed);
}

// Plants where big beast sniffs thru pointing stick to some bone that trotted, or freezes on pond with empty paw
// walked off, and way out of own for same echo ("none", "not active") few grunts away: it grabs that. Pebbles that
// rock sniffed side by side head. Howled out at 1st, 2nd, 4th, 8th sun time.
struct WayOut {
    uint32_t at, to;
    DWORD code;
    uint8_t bytes[7];
    size_t n;
    const char* what;
    // (Squint round hole before pulling man out. Empty paw: any hole this rock one.)
    bool (*fits)(CONTEXT& c) = nullptr;
    bool script = false;
};
constexpr WayOut WAYS_OUT[] = {
    {0xF9'7708, 0xF9'771F, EXCEPTION_BREAKPOINT, {0xcc, 0x31, 0xdb}, 3, "no room for a part of a task"},
    {0x529'12B4, 0x529'1454, EXCEPTION_ACCESS_VIOLATION, {0x48, 0x8b, 0x43, 0x50}, 4, "a thing whose kind is not loaded"},
    {0x4E8'F49A, 0x4E8'F4A5, EXCEPTION_ACCESS_VIOLATION, {0x8b, 0x44, 0x81, 0x08}, 4, "flags of a thing whose kind is not loaded"},
    {0x50E'5525, 0x50E'5565, EXCEPTION_ACCESS_VIOLATION, {0x80, 0xb9, 0x72, 0x0f, 0, 0, 0}, 7, "a thing whose pool page is gone"},
    {0x1A4'4954, 0x1A4'4975, EXCEPTION_ACCESS_VIOLATION, {0x48, 0x8b, 0x40, 0x20}, 4, "health for a person being removed"},
    {0x7B'619C, 0x7B'6242, EXCEPTION_ACCESS_VIOLATION, {0x4c, 0x8b, 0x3f, 0x48, 0x89, 0xf9, 0x89}, 7,
     "a piece of the map whose bytes could not be read, it stays out", &waysout::map_piece_missing},
    {0xBA'4BEC, 0xBA'4CE0, EXCEPTION_ACCESS_VIOLATION, {0x44, 0x8a, 0x80, 0xa0, 0, 0, 0}, 7,
     "a piece of the map that is not there, woken", &waysout::map_piece_not_there},
    {0x3DE'5CEA, 0x3DE'5E47, EXCEPTION_ACCESS_VIOLATION, {0x49, 0x8b, 0x3f, 0x48, 0x89, 0xf9, 0xc5}, 7,
     "a script asked about a thing that is gone, and tests the answer", &waysout::script_asks_of_nothing, true},
    {0x3DE'39F1, 0x3DE'82F7, EXCEPTION_ACCESS_VIOLATION, {0x3b, 0x50, 0x08, 0x73, 0x11, 0x0f, 0xaf}, 7,
     "a script read out of a list that is not there", &waysout::script_list_missing, true},
    {0x3DE'27EE, 0x3DE'954C, EXCEPTION_ACCESS_VIOLATION, {0x3b, 0x50, 0x08, 0x0f, 0x83, 0x4b, 0x6d}, 7,
     "a script read out of a list that is not there", &waysout::script_list_missing, true},
    {0x3DE'29D2, 0x3DE'954C, EXCEPTION_ACCESS_VIOLATION, {0x3b, 0x50, 0x08, 0x0f, 0x83, 0x67, 0x6b}, 7,
     "a script read out of a list that is not there", &waysout::script_list_missing, true},
    {0x3DE'2C30, 0x3DE'954C, EXCEPTION_ACCESS_VIOLATION, {0x3b, 0x50, 0x08, 0x0f, 0x83, 0x09, 0x69}, 7,
     "a script read out of a list that is not there", &waysout::script_list_missing, true},
    {0x3DE'2F54, 0x3DE'954C, EXCEPTION_ACCESS_VIOLATION, {0x3b, 0x50, 0x08, 0x0f, 0x83, 0xe5, 0x65}, 7,
     "a script read out of a list that is not there", &waysout::script_list_missing, true},
    {0x3DE'9530, 0x3DE'954C, EXCEPTION_ACCESS_VIOLATION, {0x3b, 0x50, 0x08, 0x73, 0x0d}, 5,
     "a script read out of a list that is not there", &waysout::script_list_missing, true},
    {0x3DE'52CB, 0x3DE'52D9, EXCEPTION_ACCESS_VIOLATION, {0x3b, 0x4a, 0x08, 0x73, 0x09}, 5,
     "a script asked where a thing lies in a list that is not there", &waysout::script_place_missing, true},
    // (Wolf squints for nearest cart. One without wheels yet no cart.)
    {0x4BE'BB60, 0x4BE'BBB1, EXCEPTION_ACCESS_VIOLATION, {0x48, 0x8b, 0x80, 0x50, 0x06, 0, 0}, 7,
     "the nearest vehicle looked for among some with no model yet", &waysout::rax_empty},
    {0x4AA'D563, 0x4AA'D5E9, EXCEPTION_ACCESS_VIOLATION, {0x49, 0x8b, 0x4e, 0x08, 0xe8}, 5,
     "a thing looked for by a model that is not there", &waysout::r14_empty},
    // (What feet touch was swept away, tally still says three. Feet touch nothing.)
    {0x33A'E356, 0x33A'E309, EXCEPTION_ACCESS_VIOLATION, {0xc5, 0xfa, 0x10, 0x44, 0x01, 0x08}, 6,
     "the ground under somebody whose list of touched things is gone", &waysout::rcx_empty_no},
    {0x33A'DB05, 0x33A'DEE9, EXCEPTION_ACCESS_VIOLATION, {0xc5, 0xf8, 0x59, 0x44, 0x38, 0x10}, 6,
     "the ground under somebody whose list of touched things is gone", &waysout::rax_empty},
    // (Asked about limb he lacks: limb sleeps, he does not writhe, teller has no name.)
    {0x69'AF23, 0x69'AF2A, EXCEPTION_ACCESS_VIOLATION, {0xf6, 0x40, 0x20, 0x01}, 4,
     "a thing asked about a part it does not have", &waysout::rax_empty_yes},
    {0x44F'41A4, 0x44F'41AF, EXCEPTION_ACCESS_VIOLATION, {0x8a, 0x80, 0x5d, 0x0e, 0x00, 0x00}, 6,
     "a person asked about a part they do not have", &waysout::rax_empty},
    {0x20F'36D9, 0x20F'36DF, EXCEPTION_ACCESS_VIOLATION, {0x8b, 0x80, 0xb8, 0x02, 0x00, 0x00}, 6,
     "a script's name asked for where none runs", &waysout::rax_empty},
    {0x19B'B7F5, 0x19B'B7D1, EXCEPTION_ACCESS_VIOLATION, {0x8b, 0x88, 0x9c, 0x00, 0x00, 0x00}, 6,
     "a thing in a list with nobody behind it", &waysout::rax_empty},
    // (Path still has feet on it, bag still has bones in it: fine, go on.)
    {0x1BB'686B, 0x1BB'686C, EXCEPTION_BREAKPOINT, {0xcc, 0x4c, 0x89, 0xf1, 0xe8}, 5,
     "a piece of the paths still in use when they were emptied"},
    {0x3DD'E8AD, 0x3DD'E8AE, EXCEPTION_BREAKPOINT, {0xcc, 0x8b, 0x3e, 0x85, 0xff}, 5,
     "objects of the scripts left when their pool went"},
    {0x2B2'258F, 0x2B2'26F6, EXCEPTION_BREAKPOINT, {0xcc, 0x8b, 0x19, 0x69, 0xd3}, 5,
     "a set of names that is full", &waysout::name_had},
    {0x6E'03DB, 0x6E'039A, EXCEPTION_ACCESS_VIOLATION, {0x48, 0x8b, 0x58, 0x08, 0x89, 0xd8}, 6,
     "an object of the scripts without a kind, met by their collector", &waysout::nameless_bone},
    {0x4BA'E4FB, 0x4BA'E5FF, EXCEPTION_ACCESS_VIOLATION, {0x8b, 0x87, 0x70, 0x01, 0x00, 0x00}, 6,
     "a helper that came when the work was over", &waysout::rdi_empty},
    {0x4F1'3BAD, 0x4F1'3BAD, EXCEPTION_ACCESS_VIOLATION, {0x45, 0x0f, 0xb7, 0x64, 0x24, 0x04}, 6,
     "an object without a place in its parent this frame", &waysout::first_stone},
    {0x4F1'4120, 0x4F1'4120, EXCEPTION_ACCESS_VIOLATION, {0x41, 0x0f, 0xb7, 0x4c, 0x24, 0x06}, 6,
     "an object without a place in its parent this frame", &waysout::first_stone},
    {0x4E7'E9A4, 0x4E7'E8C7, EXCEPTION_ACCESS_VIOLATION, {0x4d, 0x8b, 0x58, 0x30, 0x4d, 0x85, 0xdb}, 7,
     "a draw whose pass has no pipeline, left out", &waysout::next_pot},
    {0x3'3D53, 0x3'444C, EXCEPTION_ACCESS_VIOLATION, {0x8a, 0x46, 0x79, 0x38, 0x83, 0x7d}, 6,
     "a draw with no pipeline bound, left out", &waysout::no_pot},
    // (Four ask old man of sky for one row. Row was never carved: hand stays empty, as it was before they asked.)
    {0x3EA'F1F3, 0x3EA'F204, EXCEPTION_ACCESS_VIOLATION, {0x48, 0x8b, 0x44, 0x01, 0x30, 0x48, 0x85}, 7,
     "a kind of weather that is not in the table"},
    {0x3EA'F233, 0x3EA'F244, EXCEPTION_ACCESS_VIOLATION, {0x48, 0x8b, 0x44, 0x01, 0x30, 0x48, 0x85}, 7,
     "a kind of weather that is not in the table"},
    {0x3EA'F272, 0x3EA'F281, EXCEPTION_ACCESS_VIOLATION, {0x48, 0x8b, 0x44, 0x01, 0x30, 0x48, 0x85}, 7,
     "a kind of weather that is not in the table"},
    {0x3EA'F2B3, 0x3EA'F2C4, EXCEPTION_ACCESS_VIOLATION, {0x48, 0x8b, 0x44, 0x01, 0x30, 0x48, 0x85}, 7,
     "a kind of weather that is not in the table"},
};
// (How many walls were painted since dawn, if somebody counts them.)
std::atomic<uint64_t (*)()> pictures_by{nullptr};

// (Clock in millionths.)
uint64_t beats_now() {
    static const uint64_t second = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return uint64_t(f.QuadPart);
    }();
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    return uint64_t(n.QuadPart) / second * 1'000'000 + uint64_t(n.QuadPart) % second * 1'000'000 / second;
}
thread_local constinit waysout::Lungs lungs;
waysout::Wind wind_of(const CONTEXT& c) {
    const auto pictures = pictures_by.load(std::memory_order_acquire);
    return lungs.stumble(c.Rsi, pictures ? pictures() : 0, beats_now());
}

// (Told at 1st, 2nd, 4th, 8th time, with teller's face if seen.)
void told(std::atomic<uint32_t>& times, const char* what, uint32_t where, const CONTEXT& c, const char* then) {
    const uint32_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    if ((n & (n - 1)) != 0) return;
    Line line;
    line.add("guard: ").add(what).add(" title+").hex(where);
    if (const uint32_t who = waysout::script_running(c)) {
        line.add(" (script ").hex(who);
        if (const uint32_t step = waysout::script_step_at(c); step != UINT32_MAX) line.add(" at ").hex(step);
        line.add(")");
    }
    eprint_kept(line.add(": ").add(then).add(" ").dec(n).add(" times\n").view());
}

// (Somebody asked teller for this story, and it can go no further: it ends here, he that asked walks on. c sits in
// teller's seat, base is where big beast's cave starts.)
bool story_ends(CONTEXT& c, uint64_t base, uint32_t where, const char* what) {
    static std::atomic<uint32_t> times{0};
    if (!lungs.cut(beats_now())) return false;
    const CONTEXT seat = c;
    if (!waysout::story_cut(c, base)) return false;
    told(times, what, where, seat, "the call the game made of it ended there and the game went on,");
    return true;
}

// (Teller reached in pocket of nobody and walks on.)
bool pocket(EXCEPTION_POINTERS* info, uintptr_t at) {
    static std::atomic<uint32_t> times{0};
    constexpr const char* USED = "a script used a thing that is not there, at";
    constexpr const char* ROUND = "a script goes round at a thing that is not there, at";
    const EXCEPTION_RECORD& r = *info->ExceptionRecord;
    CONTEXT& c = *info->ContextRecord;
    if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.NumberParameters < 2) return false;
    uint64_t kind = r.ExceptionInformation[0], address = r.ExceptionInformation[1];
    if (address >= 0x1'0000 && (address != UINT64_MAX || kind != 0)) return false;
    const uint32_t place = in_title(at);
    if (address == UINT64_MAX && !waysout::crooked_scoop(place, c, kind, address)) return false;
    if (address >= 0x1'0000 || kind > 1) return false;
    if (waysout::pocket_place(place)) {
        const waysout::Wind wind = wind_of(c);
        if (wind == waysout::Wind::ROUND && story_ends(c, at - place, place, ROUND)) return true;
        const CONTEXT seat = c;
        if (wind == waysout::Wind::NONE || !waysout::pocket_of_nobody(c, place)) return false;
        told(times, USED, place, seat, "passed over");
        return true;
    }
    if (place != 0) return false;
    // (Carrier fell, not teller. Up to teller, over fifth carrier's house if way goes thru it.)
    CONTEXT up = c;
    uint32_t home = waysout::step_up(up) ? in_title(uintptr_t(up.Rip)) : 0;
    if (home == waysout::CARRIER_MARKS) home = waysout::step_up(up) ? in_title(uintptr_t(up.Rip)) : 0;
    if (home == 0 || !waysout::teller_sent(up, home)) return false;
    const uint64_t base = up.Rip - home;
    const waysout::Wind wind = wind_of(up);
    if (wind == waysout::Wind::ROUND && story_ends(up, base, home, ROUND)) {
        c = up;
        return true;
    }
    const CONTEXT seat = up;
    if (wind != waysout::Wind::NONE && kind == 0 && waysout::heap_of_air(up, home, address)) {
        told(times, USED, home, seat, "passed over");
    } else if (!story_ends(up, base, home, USED)) {
        return false;
    }
    c = up;
    return true;
}

// (Teller sat on his own spear, and no hole above fits him.)
bool story_over(EXCEPTION_POINTERS* info, uintptr_t at) {
    const EXCEPTION_RECORD& r = *info->ExceptionRecord;
    CONTEXT& c = *info->ContextRecord;
    const bool counts = r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION;
    uint64_t kind = 0, address = 0;
    if (!counts) {
        if (r.NumberParameters < 2) return false;
        kind = r.ExceptionInformation[0], address = r.ExceptionInformation[1];
        if (address >= 0x1'0000 && address != UINT64_MAX) return false;
    }
    const uint32_t place = in_title(at);
    if (!waysout::teller_at(place)) return false;
    if (address == UINT64_MAX && (kind != 0 || !waysout::crooked_scoop(place, c, kind, address) || address >= 0x1'0000)) return false;
    if (kind > 1) return false;
    return story_ends(c, at - place, place, counts ? "a script divided by nothing, at" : "a script used a thing that is not there, at");
}

// (Holes dug in step of own; bit up: that step sleeps this run. Asked at dawn, not in middle of a fall.)
enum Lever : uint32_t { FIRST = 1, SECOND = 2 };
uint32_t asleep = 0;
void levers_asked() {
    asleep = (core::step_on("A1") ? 0 : FIRST) | (core::step_on("A2") ? 0 : SECOND);
}
uint32_t lever_of(uint32_t hole) {
    constexpr uint32_t OF_FIRST[] = {0x4BE'BB60, 0x4AA'D563, 0x3EA'F1F3, 0x3EA'F233, 0x3EA'F272, 0x3EA'F2B3};
    constexpr uint32_t OF_SECOND[] = {0x33A'E356, 0x33A'DB05, 0x69'AF23, 0x44F'41A4, 0x20F'36D9, 0x19B'B7F5, 0x1BB'686B,
                                      0x3DD'E8AD, 0x2B2'258F, 0x6E'03DB, 0x4BA'E4FB, 0x4F1'3BAD, 0x4F1'4120, 0x4E7'E9A4, 0x3'3D53,
                                      0x3DE'27EE, 0x3DE'29D2, 0x3DE'2C30, 0x3DE'2F54, 0x3DE'9530, 0x3DE'52CB};
    if (std::ranges::find(OF_FIRST, hole) != std::end(OF_FIRST)) return FIRST;
    return std::ranges::find(OF_SECOND, hole) != std::end(OF_SECOND) ? SECOND : 0;
}

bool way_out(EXCEPTION_POINTERS* info) {
    static std::array<std::atomic<uint32_t>, std::size(WAYS_OUT)> times{};
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    const uintptr_t at = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    const bool stories = (asleep & SECOND) == 0;
    if (code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_INT_OVERFLOW) return stories && story_over(info, at);
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_BREAKPOINT) return false;
    if (stories && pocket(info, at)) return true;
    for (size_t i = 0; i < std::size(WAYS_OUT); i++) {
        const WayOut& w = WAYS_OUT[i];
        // (cave wall wakes on 64 KiB.)
        if (((at ^ w.at) & 0xffff) != 0 || w.code != code || in_title(at) != w.at) continue;
        if (std::memcmp(reinterpret_cast<const void*>(at), w.bytes, w.n) != 0) continue;
        if (asleep != 0 && (lever_of(w.at) & asleep) != 0) continue;
        const uint32_t script = w.script ? waysout::script_running(*info->ContextRecord) : 0;
        if (w.script && stories) {
            const waysout::Wind wind = wind_of(*info->ContextRecord);
            if (wind == waysout::Wind::ROUND && story_ends(*info->ContextRecord, at - w.at, w.at, "a script goes round at a thing that is not there, at"))
                return true;
            if (wind == waysout::Wind::NONE) break;
        }
        if (w.fits && !w.fits(*info->ContextRecord)) continue;
        info->ContextRecord->Rip = at - w.at + w.to;
        const uint32_t n = times[i].fetch_add(1, std::memory_order_relaxed) + 1;
        if ((n & (n - 1)) == 0) {
            Line line;
            line.add("guard: ").add(w.what);
            if (w.script) line.add(" (script ").hex(script).add(")");
            eprint_kept(line.add(": passed over ").dec(n).add(" times\n").view());
        }
        return true;
    }
    return code == EXCEPTION_ACCESS_VIOLATION && stories && story_over(info, at);
}

// Stumble at one footpath one more sun and one more sun (watchman steps in each sun time): eight full belly smoke
// signs of it, behind that at each power of two.
bool reported_enough(const EXCEPTION_RECORD& r) {
    struct Seen {
        std::atomic<uint64_t> key{0};
        std::atomic<uint32_t> times{0};
    };
    static std::array<Seen, 64> seen;
    const uint64_t key = reinterpret_cast<uint64_t>(r.ExceptionAddress) ^ uint64_t(r.ExceptionCode) << 32 | 1;
    for (size_t i = 0; i < seen.size(); i++) {
        Seen& s = seen[(key / 2 + i) % seen.size()];
        uint64_t had = 0;
        if (!s.key.compare_exchange_strong(had, key, std::memory_order_relaxed) && had != key) continue;
        const uint32_t n = s.times.fetch_add(1, std::memory_order_relaxed) + 1;
        return n > 8 && (n & (n - 1)) != 0;
    }
    return false;
}

LONG CALLBACK handler(EXCEPTION_POINTERS* info) {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (way_out(info)) return EXCEPTION_CONTINUE_EXECUTION;
    // Grunt of old cave's CPU this one lacks: emulated, big beast trots on.
    if (code == EXCEPTION_ILLEGAL_INSTRUCTION) {
        const int32_t r = console::emulate(*info->ContextRecord);
        if (r != 0) return r;
        if (skip_write_back(*info->ContextRecord)) return EXCEPTION_CONTINUE_EXECUTION;
    }
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_PRIV_INSTRUCTION:
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
        case EXCEPTION_STACK_OVERFLOW:
        case EXCEPTION_BREAKPOINT:
        case kHeapDamaged:
            if (reported_enough(*info->ExceptionRecord)) break;
            report("first-chance exception", info, false);
            if (watchdog_ends(*info->ExceptionRecord)) dump_stacks(&eprint_kept);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI filter(EXCEPTION_POINTERS* info) {
    report("unhandled exception", info, true);
    return EXCEPTION_CONTINUE_SEARCH;
}

size_t give(const Line& line, char* out, size_t room) {
    const size_t n = std::min(line.view().size(), room);
    std::memcpy(out, line.view().data(), n);
    return n;
}

// VICIOUS_CRASH_STACK in pebbles, no more than 256 KB.
ULONG stack_kept() {
    static const ULONG bytes = [] {
        char v[8]{};
        const DWORD n = GetEnvironmentVariableA("VICIOUS_CRASH_STACK", v, sizeof v);
        ULONG kb = 32;
        if (n > 0 && n < sizeof v) (void)std::from_chars(v, v + n, kb);
        return std::min<ULONG>(kb, 256) * 1024;
    }();
    return bytes;
}

}  // Namespace

void eprint(std::string_view text) { write_out(GetStdHandle(STD_ERROR_HANDLE), text); }

void eprint_kept(std::string_view text) {
    eprint(text);
    write_out(log_file.load(std::memory_order_acquire), text);
}

std::string locate(uintptr_t address) {
    Line line;
    return std::string(line.place(address).view());
}

void keep_crash_stack() {
    // Down hill 512 KB hunter hungers for what it.
    constexpr ULONG_PTR kSmall = 512 * 1024;
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    ULONG bytes = stack_kept();
    if (bytes != 0 && high - low >= kSmall) SetThreadStackGuarantee(&bytes);
}

namespace {
// Trick that hoards sunrise's plant in pocket unwound thru it: if so what that pocket clutches lies on stone stack
// [low, high). Wild one unwinder sniff it and stumble in belly this smoke sign.
bool frame_register_ok(const RUNTIME_FUNCTION& entry, uintptr_t image, const CONTEXT& c, uintptr_t low, uintptr_t high) {
    // (its unwind data: version and flags, prolog, codes, then the register)
    const uint8_t r = reinterpret_cast<const uint8_t*>(image + entry.UnwindData)[3] & 15;
    if (r == 0) return true;
    const DWORD64 at = (&c.Rax)[r];
    return at >= low && at < high;
}
}  // Namespace

// Code without unwind data (our thunks, leaf tricks) grabbed to bring home footpath at rsp.
size_t unwind_into(const CONTEXT& from, uintptr_t low, uintptr_t high, uint64_t* frames) {
    // RtlVirtualUnwind scratches camp mood with 16-pebble aligned put aways: twin of our own (CONTEXT declared
    // 16-pebble aligned).
    CONTEXT c = from;
    size_t n = 0;
    frames[n++] = c.Rip;
    while (n < kMaxFrames) {
        // Freeze where looking stone stack stumble in belly this handler.
        const uintptr_t rsp = uintptr_t(c.Rsp);
        if (rsp < low || rsp + 8 > high) break;
        DWORD64 image = 0;
        PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(c.Rip, &image, nullptr);
        if (!entry) {
            c.Rip = *reinterpret_cast<const DWORD64*>(rsp);
            c.Rsp += 8;
        } else {
            if (!frame_register_ok(*entry, uintptr_t(image), c, low, high)) break;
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

}  // Namespace vicious::loader

using namespace vicious::loader;

extern "C" int32_t vicious_loader_crash_log_to(const uint16_t* path, size_t len) {
    const HANDLE file = CreateFileW(std::wstring(reinterpret_cast<const wchar_t*>(path), len).c_str(), FILE_APPEND_DATA,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 0;
    HANDLE none = nullptr;
    if (log_file.compare_exchange_strong(none, file, std::memory_order_acq_rel)) {
        crash_dump_ready(std::wstring(reinterpret_cast<const wchar_t*>(path), len));
        return 1;
    }
    CloseHandle(file);
    return 0;
}

extern "C" void vicious_loader_log_crash(const char* text, size_t len) {
    const Turn turn;
    entry_head();
    say(std::string_view(text, len), true);
    say("\n", true);
    title_output();
    write_out(log_file.load(std::memory_order_acquire), "\n");
}

extern "C" void vicious_loader_note_title_output(const char* text, size_t len) {
    if (len == 0) return;
    std::lock_guard<std::mutex> lock(said_lock);
    if (said.size() == kSaidLines) said.pop_front();
    said.emplace_back(text, len);
}

extern "C" void vicious_loader_report_crashes(int32_t with_tls_watch) {
    // Handlers that just sniff spirit anger they tossed; big-beast own filter, one time it lays one, grabs plant of
    // ours and shouts vicious_loader_report_unhandled head.
    keep_crash_stack();
    modules_start();
    levers_asked();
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

extern "C" size_t vicious_loader_locate(uintptr_t pc, char* out, size_t room) {
    Line line;
    return give(line.place(pc), out, room);
}

extern "C" size_t vicious_loader_memory_at(uintptr_t address, char* out, size_t room) {
    Line line;
    memory_at(line, address);
    return give(line, out, room);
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

extern "C" uint32_t vicious_loader_cmp_flags(uint64_t a, uint64_t b) {
    return console::cmp_flags(a, b);
}

extern "C" void vicious_loader_pictures_by(uint64_t (*count)(void)) {
    vicious::loader::pictures_by.store(count, std::memory_order_release);
}

extern "C" void vicious_loader_crash_lines_add(vicious_loader_crash_line_source source) {
    using namespace vicious::loader;
    const size_t i = line_sources_taken.fetch_add(1, std::memory_order_acq_rel);
    if (i < LINE_SOURCES_MOST) line_sources[i].store(source, std::memory_order_release);
}
