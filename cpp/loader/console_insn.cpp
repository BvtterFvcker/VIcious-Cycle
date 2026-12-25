// Instructions of the console's processor that the host's may lack, done in
// software (cpp\loader\console_insn.h, cpp\bridge\loader.h).
//
// The title was compiled for the console's processor (Zen 2) and uses some
// of its instructions that other processors do not have: `clzero`, `rdpru`,
// `monitorx` and `mwaitx`, SSE4a's `extrq` and `insertq`, and `rdpid` and
// `clwb`, which older processors lack. On a host without one, the
// instruction raises an illegal-instruction exception; `emulate`, called by
// the crash handler on the faulting thread, does its work on the thread's
// context and steps over it. Everything else is left to the caller (`ud2`,
// the title's own trap, among it).
//
// The handler runs very often: the title zeroes memory with a `clzero` loop
// all through a frame, one exception per 64-byte line. So that loop is
// recognised and done whole in one exception, and Windows is asked as little
// as possible. Whether memory may be written is asked once per region and
// remembered per thread (Regions): a VirtualQuery walks the pages of the
// region it answers for and takes milliseconds in the title's large heaps.
// Whether the page after the faulting instruction's may be read, once per
// instruction address (Answers). Nothing on the path of every exception
// allocates or blocks.
//
// The busiest ones are replaced in the title's code the first time they
// fault, so that they never fault again: `monitorx` and `mwaitx` by a no-op
// and `pause` (VICIOUS_PATCH_WAITS=report|1), the zeroing
// loop by a jump to the same loop with plain stores (VICIOUS_PATCH_CLZERO=
// report|1), `extrq` and `insertq` with immediates by a jump to the same field
// move in SSE2 code (VICIOUS_PATCH_FIELDS=report|1). 0: emulated each time.
// On a processor without the console's waits but with its own (WAITPKG), both
// waits are replaced by those before title code runs (VICIOUS_OWN_WAITS=0:
// not). See vicious_loader_patches_start.
#include "loader/console_insn.h"

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/loader.h"
#include "loader/decode.h"
#include "loader/log.h"

namespace vicious::loader::console {
namespace {

// The host's page size: the faulting instruction's page is readable, the
// next one need not be.
constexpr uint64_t kPage = 0x1000;
// The line `clzero` zeroes.
constexpr uint64_t kLine = 64;
// The bytes decoded at Rip: the zeroing loop's four instructions at their
// longest (15 bytes each).
constexpr size_t kWindow = 64;
// The most bytes one exception zeroes in a loop; the loop resumes with the
// next exception.
constexpr uint64_t kZeroBudget = 1ull << 30;
// The answers a remembered region gives before it is forgotten, so that a
// region freed or protected meanwhile does not stay writable for long.
constexpr uint32_t kRegionUses = 4096;
// The lengths a `clwb` with a memory operand can have.
constexpr uint64_t kClwbMin = 4, kClwbMax = 15;
// The bytes left in the faulting instruction's page from which the caller
// tells a `clwb` (it reads no further than the page).
constexpr uint64_t kCallerReads = 15;
// The emulated count from which every power of two is reported.
constexpr uint64_t kReportFrom = 1ull << 16;

// The arithmetic flags in RFLAGS.
constexpr uint32_t CF = 1u << 0, PF = 1u << 2, AF = 1u << 4, ZF = 1u << 6, SF = 1u << 7, OF = 1u << 11;
constexpr uint32_t kArithmetic = CF | PF | AF | ZF | SF | OF;

void debug(const std::string& text) { log(Level::Debug, "console_insn", text); }

// The name in the log, and the bit that says it was logged once.
struct KindInfo {
    const char* name;
    uint32_t bit;
};
KindInfo kind_info(Kind k) {
    switch (k) {
        case Kind::Clzero: return {"clzero", 1u << 0};
        case Kind::ZeroLoop: return {"clzero loop", 1u << 1};
        case Kind::Rdpru: return {"rdpru", 1u << 2};
        case Kind::Rdpid: return {"rdpid", 1u << 3};
        case Kind::Monitorx: return {"monitorx", 1u << 4};
        case Kind::Mwaitx: return {"mwaitx", 1u << 5};
        case Kind::Clwb: return {"clwb", 1u << 6};
        case Kind::Extrq: return {"extrq", 1u << 7};
        case Kind::Insertq: return {"insertq", 1u << 8};
        default: return {"replaced clwb", 1u << 9};
    }
}

// What follows a `clzero`: the zeroing loop (its limit register's number and
// the address after its `jb`), something else, or bytes that end too soon.
enum class TailKind { Loop, Not, Short };
struct Tail {
    TailKind kind;
    int limit = 0;
    uint64_t end = 0;
};

// Whether the instructions after the `clzero` at `at` (the next ones start
// `from` bytes into `bytes`) are the rest of the zeroing loop.
Tail zero_loop(const uint8_t* bytes, size_t len, size_t from, uint64_t at) {
    // Each step decodes one instruction and checks it; the bytes running out
    // at any step leave the answer open.
    size_t pos = from;
    auto next = [&](Insn& out) {
        out = decode(bytes + pos, len - pos, at + pos);
        if (out.no_more()) return false;
        // An instruction that is none moves the decoder on by one byte, as
        // the old decoder did; nothing after it is read here.
        pos += out.ok() ? out.len() : 1;
        return true;
    };
    Insn add;
    if (!next(add)) return {TailKind::Short};
    uint64_t imm = 0;
    const ZydisDecodedOperand* o1 = add.visible(1);
    const bool adds = add.mnemonic() == ZYDIS_MNEMONIC_ADD && add.is_reg(0, ZYDIS_REGISTER_RAX) && o1 &&
                      o1->type == ZYDIS_OPERAND_TYPE_IMMEDIATE && (imm = o1->imm.value.u, imm == kLine);
    if (!adds) return {TailKind::Not};
    Insn cmp;
    if (!next(cmp)) return {TailKind::Short};
    int limit = -1;
    if (cmp.mnemonic() == ZYDIS_MNEMONIC_CMP && cmp.is_reg(0, ZYDIS_REGISTER_RAX) && cmp.reg(1) != ZYDIS_REGISTER_NONE &&
        cmp.reg(1) != ZYDIS_REGISTER_RAX && (cmp.opcode(ZYDIS_OPCODE_MAP_DEFAULT, 0x39) || cmp.opcode(ZYDIS_OPCODE_MAP_DEFAULT, 0x3B)))
        limit = gpr_number(cmp.reg(1));
    if (limit < 0) return {TailKind::Not};
    Insn jb;
    if (!next(jb)) return {TailKind::Short};
    if (jb.mnemonic() == ZYDIS_MNEMONIC_JB && jb.near_target() == at) return {TailKind::Loop, limit, jb.next()};
    return {TailKind::Not};
}

}  // namespace

Decoded classify(const uint8_t* bytes, size_t len, uint64_t ip, bool live) {
    const Insn ins = decode(bytes, len, ip);
    Decoded d;
    d.short_ = ins.no_more();
    d.next = ins.next();
    Op op;
    const ZydisMnemonic m = ins.mnemonic();
    const int x0 = xmm_number(ins.reg(0)), x1 = xmm_number(ins.reg(1));
    switch (m) {
        case ZYDIS_MNEMONIC_CLZERO:
            if (ins.i.address_width == 64) {
                const Tail tail = zero_loop(bytes, len, ins.len(), ip);
                if (tail.kind == TailKind::Loop) {
                    d.op.kind = Kind::ZeroLoop;
                    d.op.limit = tail.limit;
                    d.next = tail.end;
                    d.short_ = false;
                    return d;
                }
                op.kind = Kind::Clzero;
                if (tail.kind == TailKind::Short) {
                    d.op = op;
                    d.short_ = true;
                    return d;
                }
            } else if (ins.i.address_width == 32) {
                op.kind = Kind::Clzero;
                op.addr32 = true;
            }
            break;
        case ZYDIS_MNEMONIC_RDPRU: op.kind = Kind::Rdpru; break;
        case ZYDIS_MNEMONIC_RDPID:
            if (const int r = gpr_number(ins.reg(0)); r >= 0) {
                op.kind = Kind::Rdpid;
                op.reg = r;
            }
            break;
        case ZYDIS_MNEMONIC_MONITORX:
            if (ins.i.address_width != 16) op.kind = Kind::Monitorx;
            break;
        case ZYDIS_MNEMONIC_MWAITX: op.kind = Kind::Mwaitx; break;
        case ZYDIS_MNEMONIC_CLWB:
            if (ins.is_memory(0)) {
                op.kind = Kind::Clwb;
                op.plain = (len >= 3 && bytes[0] == 0x66 && bytes[1] == 0x0f && bytes[2] == 0xae) ||
                           (len >= 4 && bytes[0] == 0x66 && bytes[1] >= 0x40 && bytes[1] <= 0x4f && bytes[2] == 0x0f &&
                            bytes[3] == 0xae);
            }
            break;
        case ZYDIS_MNEMONIC_EXTRQ:
            if (ins.i.raw.imm[0].size != 0) {
                if (x0 >= 0) {
                    op.kind = Kind::Extrq;
                    op.dst = x0;
                    op.field = {true, ins.imm8(0), ins.imm8(1), 0};
                }
            } else if (x0 >= 0 && x1 >= 0) {
                op.kind = Kind::Extrq;
                op.dst = x0;
                op.field = {false, 0, 0, x1};
            }
            break;
        case ZYDIS_MNEMONIC_INSERTQ:
            if (x0 >= 0 && x1 >= 0) {
                op.kind = Kind::Insertq;
                op.dst = x0;
                op.src = x1;
                op.field = ins.i.raw.imm[0].size != 0 ? Field{true, ins.imm8(0), ins.imm8(1), 0} : Field{false, 0, 0, x1};
            }
            break;
        case ZYDIS_MNEMONIC_JMP:
            if (ins.len() == 2 && ins.opcode(ZYDIS_OPCODE_MAP_DEFAULT, 0xEB)) {
                const uint64_t to = ins.near_target() - ip;
                if (to >= kClwbMin && to <= kClwbMax) op.kind = Kind::Replaced;
            } else if (live && ins.opcode(ZYDIS_OPCODE_MAP_DEFAULT, 0xE9)) {
                // What replaces a wait or a zeroing loop (VICIOUS_PATCH_*=1
                // only): another thread wrote it after this one faulted on
                // the old bytes.
                op.kind = Kind::Replaced;
            }
            break;
        case ZYDIS_MNEMONIC_PAUSE:
            if (live) op.kind = Kind::Replaced;
            break;
        case ZYDIS_MNEMONIC_NOP:
            // `0f 1f /0` only: the other reg fields are reserved no-ops, not this one.
            if (live && ins.len() == 3 && ins.opcode(ZYDIS_OPCODE_MAP_0F, 0x1F) && ins.i.operand_width == 32 &&
                ins.i.raw.modrm.reg == 0)
                op.kind = Kind::Replaced;
            break;
        default: break;
    }
    d.op = op;
    return d;
}

namespace {

// The mask of a field of this length (six bits; 0 means 64).
uint64_t field_mask(uint8_t len) {
    const unsigned n = len & 63;
    return n == 0 ? ~0ull : (1ull << n) - 1;
}

// A field's length and index as a register holds them: bits 5:0 and 13:8 of
// the quadword (`extrq`'s source's low one, `insertq`'s source's high one).
void field_of(uint64_t control, uint8_t& len, uint8_t& index) {
    len = uint8_t(control & 63);
    index = uint8_t((control >> 8) & 63);
}

}  // namespace

uint64_t extrq(uint64_t value, uint8_t len, uint8_t index) { return (value >> (index & 63)) & field_mask(len); }

uint64_t insertq(uint64_t dst, uint64_t src, uint8_t len, uint8_t index) {
    const uint64_t mask = field_mask(len);
    const unsigned at = index & 63;
    return (dst & ~(mask << at)) | ((src & mask) << at);
}

uint32_t cmp_flags(uint64_t a, uint64_t b) {
    const uint64_t r = a - b;
    uint32_t flags = 0;
    if (a < b) flags |= CF;
    if (std::popcount(uint8_t(r)) % 2 == 0) flags |= PF;
    if ((a ^ b ^ r) & 0x10) flags |= AF;
    if (r == 0) flags |= ZF;
    if (r >> 63) flags |= SF;
    if (((a ^ b) & (a ^ r)) >> 63) flags |= OF;
    return flags;
}

// The loop's next iterations from `rax`, `max` (1 or more) at most, as the
// processor runs them: iteration k zeroes the line of `rax + 64k`, then
// compares `rax + 64(k + 1)` with `limit`, going on while it is below. RAX
// cannot wrap before the iteration whose `cmp` first finds it not below (a
// wrap passes every limit), only at it: then the wrapped value is compared,
// as the processor does. The sums wrap at 64 bits as the processor's do.
Run zero_loop_run(uint64_t rax, uint64_t limit, uint64_t max) {
    const uint64_t gap = limit > rax ? limit - rax : 0;
    const uint64_t until_end = std::max<uint64_t>(gap / kLine + (gap % kLine != 0), 1);
    const uint64_t iterations = std::min(until_end, std::max<uint64_t>(max, 1));
    const uint64_t after = rax + kLine * iterations;
    return {iterations, after, cmp_flags(after, limit), after < limit};
}

namespace {

// Writable regions Windows named, remembered by a thread: start, end,
// answers left (0: the slot is empty).
struct Regions {
    struct Slot {
        uint64_t start, end;
        uint32_t uses;
    } slots[4];
    size_t next;

    // The end of a remembered region that holds `at`; each answer is one of
    // the region's uses.
    bool find(uint64_t at, uint64_t& end) {
        for (Slot& s : slots)
            if (s.uses > 0 && s.start <= at && at < s.end) {
                --s.uses;
                end = s.end;
                return true;
            }
        return false;
    }
    void remember(uint64_t start, uint64_t end) {
        size_t i = next % 4;
        for (size_t k = 0; k < 4; ++k)
            if (slots[k].uses == 0) {
                i = k;
                break;
            }
        slots[i] = {start, end, kRegionUses};
        next = (i + 1) % 4;
    }
};

// Answers Windows gave a thread about the page after an instruction's: the
// instruction's address, and whether that page is readable.
struct Answers {
    struct Slot {
        bool held;
        uint64_t at;
        bool readable;
    } slots[4];
    size_t next;

    bool get(uint64_t at, bool& readable) const {
        for (const Slot& s : slots)
            if (s.held && s.at == at) {
                readable = s.readable;
                return true;
            }
        return false;
    }
    void put(uint64_t at, bool readable) {
        const size_t i = next % 4;
        slots[i] = {true, at, readable};
        next = (i + 1) % 4;
    }
};

thread_local Regions regions{};
thread_local Answers answers{};

// Exceptions handled, questions to Windows about memory, bytes the zeroing
// loops zeroed (diagnostics).
std::atomic<uint64_t> emulated{0}, memory_queries{0}, zeroed{0};
// What each question to Windows about memory is told to
// (vicious_loader_on_memory_query), or null.
std::atomic<vicious_loader_memory_query_t> told{nullptr};
// The kinds of Op logged once, by kind_info's bits.
std::atomic<uint32_t> logged{0};
// A thread is replacing code (jump_over, patch).
std::atomic<bool> replacing{false};

// Why a question was asked: a writable region the thread does not remember,
// one whose uses ran out, the next page's readability.
enum Why : uint8_t { First = 0, RanOut = 1, NextPage = 2 };

uint64_t qpc() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return uint64_t(t.QuadPart);
}

uint64_t qpf() {
    static const uint64_t f = [] {
        LARGE_INTEGER t;
        QueryPerformanceFrequency(&t);
        return uint64_t(std::max<LONGLONG>(t.QuadPart, 1));
    }();
    return f;
}

// What Windows says of the region that holds `at`.
bool query(uint64_t at, Why why, MEMORY_BASIC_INFORMATION& info) {
    memory_queries.fetch_add(1, std::memory_order_relaxed);
    std::memset(&info, 0, sizeof info);
    const vicious_loader_memory_query_t telling = told.load(std::memory_order_acquire);
    const uint64_t began = telling ? qpc() : 0;
    const bool asked = VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof info) != 0;
    if (telling) {
        const uint64_t ticks = qpc() - began;
        const uint64_t ns = ticks / qpf() * 1'000'000'000 + ticks % qpf() * 1'000'000'000 / qpf();
        telling(why, ns, uint64_t(uintptr_t(info.BaseAddress)), uint64_t(info.RegionSize));
    }
    return asked;
}

// The end of the writable region that holds `at`, or false if `at` may not
// be written. Writable: committed, read-write or execute-read-write (a
// caching modifier aside; a guard page is not). Asks Windows only when the
// thread remembers no such region. `held` is set when Windows says that `at`
// is reserved, or committed without write access: memory another handler may
// open at a write to it (zero_held).
bool writable_end(uint64_t at, uint64_t& end, bool& held) {
    held = false;
    if (regions.find(at, end)) return true;
    // (Diagnostics: a remembered region that holds `at` with no uses left.)
    bool ran_out = false;
    for (const Regions::Slot& s : regions.slots)
        if (s.uses == 0 && s.start <= at && at < s.end) ran_out = true;
    MEMORY_BASIC_INFORMATION info;
    if (!query(at, ran_out ? RanOut : First, info)) return false;
    const DWORD protect = info.Protect & ~DWORD(PAGE_NOCACHE | PAGE_WRITECOMBINE);
    if (info.State != MEM_COMMIT || (protect != PAGE_READWRITE && protect != PAGE_EXECUTE_READWRITE)) {
        held = info.State == MEM_RESERVE || (info.State == MEM_COMMIT && (protect & PAGE_GUARD) == 0);
        return false;
    }
    const uint64_t start = uint64_t(uintptr_t(info.BaseAddress));
    const uint64_t size = uint64_t(info.RegionSize);
    end = start + size < start ? ~0ull : start + size;
    regions.remember(start, end);
    return true;
}

// Zeroes the line at `line`, in memory held back from writes on purpose: a
// block whose writes are watched, or one committed when it is first touched.
// The fault of the store goes to the handlers that open such memory, as the
// `clzero`'s own does on a processor that has it, and the store then goes
// through. False when none opens it: nothing is written.
bool zero_held(uint64_t line) {
    __try {
        volatile uint64_t* const words = reinterpret_cast<volatile uint64_t*>(line);
        for (size_t i = 0; i < kLine / sizeof(uint64_t); ++i) words[i] = 0;
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// Whether the page after the one holding `rip` is readable, asked once per
// address and thread.
bool next_page_readable(uint64_t rip) {
    bool readable = false;
    if (answers.get(rip, readable)) return readable;
    const uint64_t page = (rip & ~(kPage - 1)) + kPage;
    MEMORY_BASIC_INFORMATION info;
    readable = false;
    if (query(page, NextPage, info)) {
        const DWORD p = info.Protect & 0xff;
        readable = info.State == MEM_COMMIT && (info.Protect & PAGE_GUARD) == 0 &&
                   (p == PAGE_READONLY || p == PAGE_READWRITE || p == PAGE_WRITECOPY || p == PAGE_EXECUTE_READ ||
                    p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY);
    }
    answers.put(rip, readable);
    return readable;
}

// Puts a short jump to the next instruction over the first two bytes of the
// `len`-byte instruction at `at`, so that a `clwb` there does not fault
// again. Another thread may be running the same code, so the two bytes
// change in one atomic store, which it sees whole or not at all (one that
// faulted before it finds the jump and resumes: Kind::Replaced); that needs
// them inside one aligned 8-byte word, as they are at seven addresses of
// eight. One thread replaces at a time, so that each gives the page back the
// protection it found. False where any of this cannot be had: the
// instruction is as it was.
bool jump_over(uint64_t at, size_t len) {
    const uint64_t word = at & ~7ull;
    const uint64_t shift = 8 * (at - word);
    // `EB rel8`: the displacement counts from the jump's end.
    if (len < 2 || len - 2 > 127) return false;
    const uint8_t displacement = uint8_t(len - 2);
    if (shift > 48) return false;
    if (replacing.exchange(true, std::memory_order_acquire)) return false;
    const uint64_t jump = (0xebull | uint64_t(displacement) << 8) << shift;
    const uint64_t mask = 0xffffull << shift;
    DWORD old = 0;
    const bool writable = VirtualProtect(reinterpret_cast<void*>(word), 8, PAGE_EXECUTE_READWRITE, &old) != 0;
    if (writable) {
        std::atomic_ref<uint64_t> cell(*reinterpret_cast<uint64_t*>(word));
        uint64_t v = cell.load(std::memory_order_relaxed);
        while (!cell.compare_exchange_weak(v, (v & ~mask) | jump, std::memory_order_relaxed)) {
        }
        VirtualProtect(reinterpret_cast<void*>(word), 8, old, &old);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), 2);
    }
    replacing.store(false, std::memory_order_release);
    return writable;
}

// ---------------------------------------------------------------------------
// VICIOUS_PATCH_CLZERO, VICIOUS_PATCH_WAITS and VICIOUS_PATCH_FIELDS (1 for
// all three). At 0 nothing below runs but relaxed loads per exception (and in
// classify for a short or near jump, a `pause` or a 3-byte no-op, which
// never fault of themselves).
// ---------------------------------------------------------------------------

// The switch's values, read once by vicious_loader_patches_start before
// title code runs.
constexpr uint8_t kOff = 0, kReport = 1, kLive = 2;
std::atomic<uint8_t> patch_clzero_mode{kOff}, patch_waits_mode{kOff}, patch_fields_mode{kOff};

// Whether a switch patches: only then can an exception find what a patch
// writes where an instruction faulted (Kind::Replaced).
bool patches_live() {
    return patch_clzero_mode.load(std::memory_order_relaxed) == kLive ||
           patch_waits_mode.load(std::memory_order_relaxed) == kLive ||
           patch_fields_mode.load(std::memory_order_relaxed) == kLive;
}

// Whether a switch is set (the handler is timed and counted).
bool patches_counting() {
    return patch_clzero_mode.load(std::memory_order_relaxed) != kOff ||
           patch_waits_mode.load(std::memory_order_relaxed) != kOff ||
           patch_fields_mode.load(std::memory_order_relaxed) != kOff;
}

// The kinds of Op, in kind_info's bit order.
constexpr size_t kKinds = 10;
constexpr const char* kKindNames[kKinds] = {"clzero", "clzero loop", "rdpru", "rdpid", "monitorx", "mwaitx", "clwb",
                                            "extrq", "insertq", "replaced meanwhile"};
// Exceptions emulated by kind, and the handler's ticks for them.
std::atomic<uint64_t> by_kind[kKinds]{}, ticks_by_kind[kKinds]{};
// The longest one exception took, in ticks.
std::atomic<uint64_t> ticks_most{0};
std::atomic<uint64_t> ticks_per_second{1};
// When the switches were read (the whole run's line counts from it); 0: not yet.
std::atomic<uint64_t> start_ticks{0};

void count_exception(Kind k, uint64_t ticks) {
    const size_t i = std::min<size_t>(size_t(std::countr_zero(kind_info(k).bit)), kKinds - 1);
    by_kind[i].fetch_add(1, std::memory_order_relaxed);
    ticks_by_kind[i].fetch_add(ticks, std::memory_order_relaxed);
    uint64_t most = ticks_most.load(std::memory_order_relaxed);
    while (ticks > most && !ticks_most.compare_exchange_weak(most, ticks, std::memory_order_relaxed)) {
    }
}

// Distinct places seen, per kind of site (zeroing loops, waits, field moves): an address
// each, bit 63 set when it can be replaced. Open addressing, no lock, no
// allocation; full tables stop counting new places.
constexpr size_t kSitesZero = 0, kSitesWait = 1, kSitesField = 2, kSiteKinds = 3, kSiteSlots = 512;
std::atomic<uint64_t> sites[kSiteKinds][kSiteSlots]{};
// Per kind of site: seen, could be replaced (report) or replaced (1).
std::atomic<uint64_t> site_counts[kSiteKinds][3]{};

// Notes `at` as a place of `kind` (once per place); `ok`: it can be replaced.
void site_seen(size_t kind, uint64_t at, bool ok) {
    if (kind >= kSiteKinds) return;
    const uint64_t key = at | (uint64_t(ok) << 63);
    size_t i = size_t((at * 0x9e3779b97f4a7c15ull) >> 55) % kSiteSlots;
    for (size_t n = 0; n < kSiteSlots; ++n) {
        uint64_t held = 0;
        if (sites[kind][i].compare_exchange_strong(held, key, std::memory_order_relaxed)) {
            site_counts[kind][0].fetch_add(1, std::memory_order_relaxed);
            if (ok) site_counts[kind][1].fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if ((held & ~(1ull << 63)) == at) return;
        i = (i + 1) % kSiteSlots;
    }
}

// Why a place was not replaced.
constexpr size_t kRefusals = 7;
constexpr size_t R_BYTES = 0, R_CROSSES = 1, R_REACH = 2, R_FULL = 3, R_BUSY = 4, R_CHANGED = 5, R_NO_CX16 = 6;
constexpr const char* kRefusalNames[kRefusals] = {
    "bytes not as expected", "crosses 16 aligned bytes",           "no room within reach", "room full",
    "another thread replacing", "bytes changed or page not writable", "no cmpxchg16b",
};
std::atomic<uint64_t> refused[kRefusals]{};
// The first refused places: address, reason in the top byte.
std::atomic<uint64_t> refused_at[8]{};
std::atomic<size_t> refused_taken{0};
// The first place replaced, per kind of site (for the line).
std::atomic<uint64_t> first_patched[kSiteKinds]{};

void refuse(size_t kind, size_t reason, uint64_t at) {
    site_seen(kind, at, false);
    refused[std::min(reason, kRefusals - 1)].fetch_add(1, std::memory_order_relaxed);
    const size_t i = refused_taken.fetch_add(1, std::memory_order_relaxed);
    if (i < 8) refused_at[i].store(at | (uint64_t(reason) << 56), std::memory_order_relaxed);
}

void patched(size_t kind, uint64_t at) {
    site_seen(kind, at, true);
    site_counts[kind][2].fetch_add(1, std::memory_order_relaxed);
    uint64_t none = 0;
    first_patched[kind].compare_exchange_strong(none, at, std::memory_order_relaxed);
}

// Room for the stubs within a near jump of the title's code: its address
// (0: none) and the bytes handed out.
std::atomic<uint64_t> room_at{0}, room_used{0};
constexpr uint64_t kRoomLen = 256 << 10;
// (A stub takes kStubSlot bytes of it: a zeroing loop's is 87, a field
// move's at most 80, its constant included.)

bool has_cx16() {
    int r[4];
    __cpuid(r, 1);
    return (r[2] >> 13) & 1;
}

// Memory for code within reach of a `jmp rel32` at `at`, executable and
// writable (stubs are added while the title runs).
uint64_t room_near(uint64_t at) {
    at &= ~0xffffull;
    for (uint64_t d = 0x100000; d < 0x70000000; d += 0x100000) {
        const bool below = at >= d;
        const bool above = at + d >= at;
        for (int side = 0; side < 2; ++side) {
            if (side == 0 ? !below : !above) continue;
            const uint64_t place = side == 0 ? at - d : at + d;
            const uint64_t got = uint64_t(uintptr_t(VirtualAlloc(reinterpret_cast<void*>(place), kRoomLen,
                                                                  MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)));
            if (got) return got;
        }
    }
    return 0;
}

// What replaces the 3 bytes of a wait instruction: `nop dword [rax]`, and
// `pause; nop; nop`.
bool wait_patch(Kind k, uint8_t out[3]) {
    if (k == Kind::Monitorx) {
        out[0] = 0x0f, out[1] = 0x1f, out[2] = 0x00;
        return true;
    }
    if (k == Kind::Mwaitx) {
        out[0] = 0xf3, out[1] = 0x90, out[2] = 0x90;
        return true;
    }
    return false;
}

// `jmp rel32` at `at` to `to`, if it reaches.
bool jump(uint64_t at, uint64_t to, uint8_t out[5]) {
    const int64_t rel = int64_t(to) - int64_t(at + 5);
    if (rel < INT32_MIN || rel > INT32_MAX) return false;
    const int32_t r = int32_t(rel);
    out[0] = 0xe9;
    std::memcpy(out + 1, &r, 4);
    return true;
}

// The 12-byte zeroing loop at `at` (`clzero`, `add rax, 40h`, `cmp rax, reg`,
// `jb` back) with plain stores, as code at `stub`, and its length: every
// register and the flags come out as the loop leaves them. `cmp` is the
// loop's `cmp rax, reg` (`48|4c 39 /r`, the register not RAX); false for
// another form. RCX is the scratch register, saved on the stack and back
// before the compare (whose register it may be).
bool clzero_stub(uint64_t at, uint64_t stub, const uint8_t cmp[3], uint8_t code[kStubSlot], size_t& n) {
    if ((cmp[0] != 0x48 && cmp[0] != 0x4c) || cmp[1] != 0x39 || (cmp[2] & 0xc7) != 0xc0 || (cmp[0] == 0x48 && cmp[2] == 0xc0))
        return false;
    std::memset(code, 0, kStubSlot);
    n = 0;
    auto put = [&](std::initializer_list<uint8_t> bytes) {
        for (uint8_t b : bytes) {
            if (n < kStubSlot) code[n] = b;
            ++n;
        }
    };
    put({0x51});              // push rcx
    put({0x48, 0x89, 0xc1});  // mov rcx, rax
    put({0x48, 0x83, 0xe1, 0xc0});  // and rcx, -64
    for (uint8_t k = 0; k < 8; ++k) put({0x48, 0xc7, 0x41, uint8_t(k * 8), 0, 0, 0, 0});  // mov qword [rcx + 8k], 0
    put({0x59});                    // pop rcx
    put({0x48, 0x83, 0xc0, 0x40});  // add rax, 40h
    put({cmp[0], cmp[1], cmp[2]});
    const int64_t back = -(int64_t(n) + 2);
    if (back < INT8_MIN) return false;
    put({0x72, uint8_t(int8_t(back))});  // jb the stub's start
    const uint64_t end = stub + n;
    uint8_t j[5];
    if (!jump(end, at + 12, j)) return false;
    put({j[0], j[1], j[2], j[3], j[4]});  // on to after the loop
    return n <= kStubSlot;
}

}  // namespace

bool field_stub(const Op& op, uint64_t stub, uint64_t after, uint8_t code[kStubSlot], size_t& n) {
    if (op.kind != Kind::Extrq && op.kind != Kind::Insertq) return false;
    const uint32_t len = (op.field.len & 63) == 0 ? 64 : op.field.len & 63, index = op.field.index & 63;
    if (!op.field.immediate || op.dst < 0 || op.dst > 15 || op.src < 0 || op.src > 15 || len + index > 64 || (stub & 15) != 0)
        return false;
    std::memset(code, 0xcc, kStubSlot);
    n = 0;
    auto put = [&](std::initializer_list<uint32_t> bytes) {
        for (uint32_t b : bytes) {
            if (n < kStubSlot) code[n] = uint8_t(b);
            ++n;
        }
    };
    // `prefix [REX] 0f op ModRM`, the registers by number.
    auto sse = [&](uint32_t prefix, uint32_t opcode, uint32_t reg, uint32_t rm, uint32_t mode) {
        put({prefix});
        if (reg > 7 || rm > 7) put({0x40 | (reg > 7 ? 4u : 0u) | (rm > 7 ? 1u : 0u)});
        put({0x0f, opcode, mode | (reg & 7) << 3 | (rm & 7)});
    };
    const uint32_t d = uint32_t(op.dst), from = uint32_t(op.src);
    if (op.kind == Kind::Extrq) {
        sse(0x66, 0x73, 6, d, 0xc0), put({64 - len - index});  // psllq d, what lies above the field
        sse(0x66, 0x73, 2, d, 0xc0), put({64 - len});          // psrlq d, down to bit 0
        sse(0xf3, 0x7e, d, d, 0xc0);                           // movq d, d (the high quadword zeroed)
    } else {
        uint32_t s = 0;  // a scratch register, kept on the stack
        while (s == d || s == from) ++s;
        put({0x48, 0x8d, 0x64, 0x24, 0xf0});                       // lea rsp, [rsp - 16]
        sse(0xf3, 0x7f, s, 4, 0x00), put({0x24});                  // movdqu [rsp], s
        sse(0x66, 0x6f, s, from, 0xc0);                            // movdqa s, src
        sse(0x66, 0x73, 6, s, 0xc0), put({64 - len});              // psllq s: the field's bits at the top
        sse(0x66, 0x73, 2, s, 0xc0), put({64 - len - index});      // psrlq s: at its place
        sse(0xf3, 0x7e, s, s, 0xc0);                               // movq s, s
        sse(0x66, 0xdb, d, 5, 0x00);                               // pand d, [rip + keep]
        const size_t keep_at = n;
        put({0, 0, 0, 0});
        sse(0x66, 0xeb, d, s, 0xc0);               // por d, s
        sse(0xf3, 0x6f, s, 4, 0x00), put({0x24});  // movdqu s, [rsp]
        put({0x48, 0x8d, 0x64, 0x24, 0x10});       // lea rsp, [rsp + 16]
        // keep: d's bits outside the field; its high quadword goes to zero.
        const size_t keep = (n + 5 + 15) & ~size_t(15);
        if (keep + 16 > kStubSlot) return false;
        const uint64_t bits[2] = {~(field_mask(op.field.len) << index), 0};
        std::memcpy(code + keep, bits, 16);
        const int32_t rel = int32_t(keep - (keep_at + 4));
        std::memcpy(code + keep_at, &rel, 4);
        uint8_t on[5];
        if (!jump(stub + n, after, on)) return false;
        std::memcpy(code + n, on, 5);
        n = keep + 16;
        return true;
    }
    uint8_t on[5];
    if (n + 5 > kStubSlot || !jump(stub + n, after, on)) return false;
    put({on[0], on[1], on[2], on[3], on[4]});
    return true;
}

bool wait_arm(const uint8_t bytes[kArmSeen], uint8_t out[kArmLen]) {
    static constexpr uint8_t was[kArmSeen] = {0x31, 0xc9, 0x31, 0xd2, 0x0f, 0x01, 0xfa, 0x48, 0x8b, 0x17};
    if (std::memcmp(bytes, was, kArmSeen) != 0) return false;
    // umonitor rax; xor ecx, ecx; nop
    static constexpr uint8_t now[kArmLen] = {0xf3, 0x0f, 0xae, 0xf0, 0x31, 0xc9, 0x90};
    std::memcpy(out, now, kArmLen);
    return true;
}

bool wait_stub(const uint8_t bytes[kWaitSeen], uint64_t at, uint64_t stub, uint8_t out[kJumpLen], uint8_t code[kStubSlot],
               size_t& n) {
    static constexpr uint8_t was[kWaitSeen] = {0xb9, 0x02, 0x00, 0x00, 0x00, 0x31, 0xc0, 0x0f, 0x01, 0xfb, 0x48, 0x8b, 0x17};
    if (std::memcmp(bytes, was, kWaitSeen) != 0 || !jump(at, stub, out)) return false;
    static constexpr uint8_t body[] = {
        0x0f, 0x31,                    // rdtsc
        0x01, 0xd8,                    // add eax, ebx
        0x83, 0xd2, 0x00,              // adc edx, 0 (EDX:EAX: when the wait is up)
        0x31, 0xc9,                    // xor ecx, ecx (the deeper of its two rests)
        0xf2, 0x0f, 0xae, 0xf1,        // umwait ecx
        0xb9, 0x02, 0x00, 0x00, 0x00,  // mov ecx, 2
        0x31, 0xc0,                    // xor eax, eax
    };
    std::memset(code, 0xcc, kStubSlot);
    std::memcpy(code, body, sizeof body);
    if (!jump(stub + sizeof body, at + kWaitLen, code + sizeof body)) return false;
    n = sizeof body + kJumpLen;
    return true;
}

namespace {

// Whether this processor lacks `monitorx` and `mwaitx` and has WAITPKG.
bool waits_of_its_own() {
    int r[4];
    __cpuid(r, 0x80000000);
    if (uint32_t(r[0]) >= 0x80000001u) {
        __cpuid(r, 0x80000001);
        if ((r[2] >> 29) & 1) return false;
    }
    __cpuid(r, 0);
    if (r[0] < 7) return false;
    __cpuidex(r, 7, 0);
    return (r[2] >> 5) & 1;
}

// The code of the image at `image`: each executable section's start and length.
std::vector<std::pair<uint64_t, uint64_t>> code_of(uintptr_t image) {
    std::vector<std::pair<uint64_t, uint64_t>> out;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return out;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + uint32_t(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE) return out;
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        if (s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) out.emplace_back(image + s[i].VirtualAddress, s[i].Misc.VirtualSize);
    return out;
}

// Writes over the title's code while none of it runs yet.
bool write_early(uint64_t at, const uint8_t* bytes, size_t len) {
    void* p = reinterpret_cast<void*>(at);
    DWORD old = 0;
    if (!VirtualProtect(p, len, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(p, bytes, len);
    VirtualProtect(p, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, len);
    return true;
}

// Puts this processor's own waits in the place of the title's, before any of
// its code runs. A wait rests only on an address armed by the same processor's
// instruction, so the waits go in once every arming has; until then, and on
// any other form of either, the title's own are met at their fault.
void own_waits(uintptr_t image) {
    std::vector<uint64_t> arms, waits;
    for (const auto& [start, len] : code_of(image)) {
        const auto* p = reinterpret_cast<const uint8_t*>(start);
        const auto* end = p + len;
        // Each holds `0f 01`, then `fa` (arming) or `fb` (wait).
        for (const uint8_t* q = p; q + 6 < end; ++q) {
            q = static_cast<const uint8_t*>(std::memchr(q, 0x0f, size_t(end - 6 - q)));
            if (!q) break;
            if (q[1] != 0x01 || (q[2] != 0xfa && q[2] != 0xfb) || q - p < 7) continue;
            uint8_t arm[kArmLen], jmp[kJumpLen], code[kStubSlot];
            size_t n = 0;
            const uint64_t at = uint64_t(uintptr_t(q));
            if (wait_arm(q - 4, arm)) arms.push_back(at - 4);
            if (wait_stub(q - 7, at - 7, at - 7, jmp, code, n)) waits.push_back(at - 7);
        }
    }
    const uint64_t room = room_at.load(std::memory_order_relaxed);
    size_t armed = 0, waiting = 0;
    if (!waits.empty() && room != 0)
        for (const uint64_t at : arms) {
            uint8_t arm[kArmLen];
            if (wait_arm(reinterpret_cast<const uint8_t*>(at), arm) && write_early(at, arm, kArmLen)) {
                patched(kSitesWait, at);
                ++armed;
            }
        }
    if (armed != 0 && armed == arms.size())
        for (const uint64_t at : waits) {
            const uint64_t offset = room_used.fetch_add(kStubSlot, std::memory_order_relaxed);
            uint8_t jmp[kJumpLen], code[kStubSlot];
            size_t n = 0;
            if (offset + kStubSlot > kRoomLen || !wait_stub(reinterpret_cast<const uint8_t*>(at), at, room + offset, jmp, code, n))
                continue;
            std::memcpy(reinterpret_cast<void*>(room + offset), code, n);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(room + offset), n);
            if (write_early(at, jmp, kJumpLen)) {
                patched(kSitesWait, at);
                ++waiting;
            }
        }
    log(Level::Info, "console_insn",
        std::format("the title's timed waits rest on this processor's own (VICIOUS_OWN_WAITS): {} of {} armings, {} of {} waits",
                    armed, arms.size(), waiting, waits.size()));
}

// Why the zeroing loop at `at`, `code` its bytes, cannot be replaced; -1 if
// it can (room and reach aside). Only the exact 12-byte form: `clzero`
// (`0f 01 fc`), `add rax, 40h` (`48 83 c0 40`), `cmp rax, reg` (`48|4c 39
// /r`), `jb` back 12 (`72 f4`).
int clzero_refusal(uint64_t at, const uint8_t* code, size_t len) {
    static constexpr uint8_t head[7] = {0x0f, 0x01, 0xfc, 0x48, 0x83, 0xc0, 0x40};
    if (len != 12 || std::memcmp(code, head, 7) != 0 || code[10] != 0x72 || code[11] != 0xf4) return int(R_BYTES);
    uint8_t stub[kStubSlot];
    size_t n = 0;
    if (!clzero_stub(at, at, code + 7, stub, n)) return int(R_BYTES);
    return (at & 15) + 5 > 16 ? int(R_CROSSES) : -1;
}

// Replaces the bytes at `at`, which are `was`, by `now` (`len` of each), in
// one locked 16-byte compare-exchange that other threads see whole (a
// thread that faulted on the old bytes finds the new ones: Kind::Replaced).
// Refused where they cross 16 aligned bytes, another thread is replacing,
// the page cannot be made writable or the bytes are neither `was` nor `now`.
int patch(uint64_t at, const uint8_t* was, const uint8_t* now_bytes, size_t len) {
    if ((at & 15) + len > 16) return int(R_CROSSES);
    if (!has_cx16()) return int(R_NO_CX16);
    // One thread at a time, so that each gives the page back the protection
    // it found (shared with jump_over).
    if (replacing.exchange(true, std::memory_order_acquire)) return int(R_BUSY);
    auto* word = reinterpret_cast<volatile long long*>(at & ~15ull);
    const size_t here = size_t(at & 15);
    DWORD old = 0;
    bool done = false;
    if (VirtualProtect(const_cast<long long*>(word), 16, PAGE_EXECUTE_READWRITE, &old) != 0) {
        alignas(16) long long now[2] = {0, 0};
        _InterlockedCompareExchange128(word, 0, 0, now);
        for (;;) {
            uint8_t bytes[16];
            std::memcpy(bytes, now, 16);
            if (std::memcmp(bytes + here, now_bytes, len) == 0) {
                done = true;
                break;
            }
            if (std::memcmp(bytes + here, was, len) != 0) break;
            std::memcpy(bytes + here, now_bytes, len);
            long long next[2];
            std::memcpy(next, bytes, 16);
            if (_InterlockedCompareExchange128(word, next[1], next[0], now)) {
                done = true;
                break;
            }
        }
        VirtualProtect(const_cast<long long*>(word), 16, old, &old);
        FlushInstructionCache(GetCurrentProcess(), const_cast<long long*>(word), 16);
    }
    replacing.store(false, std::memory_order_release);
    return done ? -1 : int(R_CHANGED);
}

// Replaces the zeroing loop at `at`, whose bytes are `code`, by a jump to a
// clzero_stub (counted either way). No thread is inside the loop's other
// instructions: none runs `clzero` natively, and the emulation does the
// whole loop or leaves Rip at the `clzero`; so the jump's five bytes may
// cover the `add`'s first two. (A loop entered at its `cmp` is fine: bytes
// 5 to 11 do not change.)
void patch_clzero(uint64_t at, const uint8_t* code, size_t len) {
    if (const int reason = clzero_refusal(at, code, len); reason >= 0) return refuse(kSitesZero, size_t(reason), at);
    const uint64_t room = room_at.load(std::memory_order_relaxed);
    uint8_t j[5];
    if (room == 0 || !jump(at, room, j) || !jump(at, room + kRoomLen, j)) return refuse(kSitesZero, R_REACH, at);
    const uint64_t offset = room_used.fetch_add(kStubSlot, std::memory_order_relaxed);
    if (offset + kStubSlot > kRoomLen) return refuse(kSitesZero, R_FULL, at);
    const uint64_t stub = room + offset;
    uint8_t body[kStubSlot];
    size_t n = 0;
    uint8_t to_stub[5];
    if (!clzero_stub(at, stub, code + 7, body, n) || !jump(at, stub, to_stub) || len < 5)
        return refuse(kSitesZero, R_BYTES, at);
    // Our own room, which nothing runs until the jump to it is in place (the
    // store below orders these bytes before it).
    std::memcpy(reinterpret_cast<void*>(stub), body, n);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(stub), n);
    const int reason = patch(at, code, to_stub, 5);
    if (reason < 0)
        patched(kSitesZero, at);
    else
        refuse(kSitesZero, size_t(reason), at);
}

// Replaces the field move `op` at `at`, whose bytes are `code`, by a jump to
// a field_stub (counted either way). The jump's five bytes lie inside the
// instruction's own six or seven; the rest of them never run.
void patch_field(const Op& op, uint64_t at, const uint8_t* code, size_t len) {
    if (!op.field.immediate || len < 6 || len > 7) return refuse(kSitesField, R_BYTES, at);
    if ((at & 15) + 5 > 16) return refuse(kSitesField, R_CROSSES, at);
    const uint64_t room = room_at.load(std::memory_order_relaxed);
    uint8_t to_stub[5];
    if (room == 0 || !jump(at, room, to_stub) || !jump(at, room + kRoomLen, to_stub)) return refuse(kSitesField, R_REACH, at);
    uint8_t body[kStubSlot];
    size_t n = 0;
    if (!field_stub(op, room, at + len, body, n)) return refuse(kSitesField, R_BYTES, at);
    const uint64_t offset = room_used.fetch_add(kStubSlot, std::memory_order_relaxed);
    if (offset + kStubSlot > kRoomLen) return refuse(kSitesField, R_FULL, at);
    const uint64_t stub = room + offset;
    if (!field_stub(op, stub, at + len, body, n) || !jump(at, stub, to_stub)) return refuse(kSitesField, R_BYTES, at);
    // As for the zeroing loop's: nothing runs it before the jump is in place.
    std::memcpy(reinterpret_cast<void*>(stub), body, n);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(stub), n);
    const int reason = patch(at, code, to_stub, 5);
    if (reason < 0)
        patched(kSitesField, at);
    else
        refuse(kSitesField, size_t(reason), at);
}

// A field move met (VICIOUS_PATCH_FIELDS): replaced, or noted as one that can be.
void field_met(const Op& op, uint64_t at, const uint8_t* code, size_t len) {
    switch (patch_fields_mode.load(std::memory_order_relaxed)) {
        case kLive: patch_field(op, at, code, len); break;
        case kReport: {
            uint8_t body[kStubSlot];
            size_t n = 0;
            site_seen(kSitesField, at,
                      len >= 6 && len <= 7 && (at & 15) + 5 <= 16 && field_stub(op, at & ~15ull, at + len, body, n));
            break;
        }
        default: break;
    }
}

// Replaces the wait instruction `k` at `at`, `code` its bytes (counted
// either way).
void patch_wait(Kind k, uint64_t at, const uint8_t* code, size_t len) {
    uint8_t now[3];
    if (len != 3 || !wait_patch(k, now)) return refuse(kSitesWait, R_BYTES, at);
    const int reason = patch(at, code, now, 3);
    if (reason < 0)
        patched(kSitesWait, at);
    else
        refuse(kSitesWait, size_t(reason), at);
}

// The counters at one moment, for the line's rates.
struct Snap {
    uint64_t at;
    uint64_t kinds[kKinds];
    uint64_t ticks[kKinds];
    uint64_t queries;

    static Snap now() {
        Snap s{};
        s.at = qpc();
        for (size_t i = 0; i < kKinds; ++i) {
            s.kinds[i] = by_kind[i].load(std::memory_order_relaxed);
            s.ticks[i] = ticks_by_kind[i].load(std::memory_order_relaxed);
        }
        s.queries = memory_queries.load(std::memory_order_relaxed);
        return s;
    }
    static Snap zero() {
        Snap s{};
        s.at = start_ticks.load(std::memory_order_relaxed);
        return s;
    }
};

std::string join(const std::vector<std::string>& parts) {
    if (parts.empty()) return "none";
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) out += (i ? ", " : "") + parts[i];
    return out;
}

const char* mode_name(uint8_t m) {
    static constexpr const char* names[3] = {"off", "report", "1"};
    return names[std::min<uint8_t>(m, 2)];
}

// The line, every 5 s with something to say and at exit.
std::string patches_line(const char* label, const Snap& from, const Snap& to) {
    uint64_t unset = 0;
    start_ticks.compare_exchange_strong(unset, qpc(), std::memory_order_relaxed);
    const double tps = double(std::max<uint64_t>(ticks_per_second.load(std::memory_order_relaxed), 1));
    const double seconds = std::max((to.at > from.at ? to.at - from.at : 0) / tps, 1e-3);
    std::vector<std::string> kinds;
    uint64_t ticks = 0;
    for (size_t i = 0; i < kKinds; ++i) {
        if (to.kinds[i] > from.kinds[i])
            kinds.push_back(std::format("{} {:.0f}", kKindNames[i], double(to.kinds[i] - from.kinds[i]) / seconds));
        ticks += to.ticks[i] > from.ticks[i] ? to.ticks[i] - from.ticks[i] : 0;
    }
    auto site_text = [](size_t k, const char* what) {
        const uint64_t seen = site_counts[k][0].load(std::memory_order_relaxed);
        const uint64_t able = site_counts[k][1].load(std::memory_order_relaxed);
        const uint64_t done = site_counts[k][2].load(std::memory_order_relaxed);
        const uint64_t first = first_patched[k].load(std::memory_order_relaxed);
        return std::format("{} seen {} (could be replaced {}, replaced {}{})", what, seen, able, done,
                           first != 0 ? std::format(", first at {:#x}", first) : std::string());
    };
    std::vector<std::string> refusals;
    for (size_t i = 0; i < kRefusals; ++i)
        if (const uint64_t n = refused[i].load(std::memory_order_relaxed)) refusals.push_back(std::format("{} {}", kRefusalNames[i], n));
    std::vector<std::string> first_refused;
    for (const auto& c : refused_at)
        if (const uint64_t v = c.load(std::memory_order_relaxed))
            first_refused.push_back(std::format("{:#x} ({})", v & ((1ull << 56) - 1),
                                                kRefusalNames[std::min<size_t>(size_t(v >> 56), kRefusals - 1)]));
    return std::format(
        "console instruction patches (VICIOUS_PATCH_CLZERO={}, VICIOUS_PATCH_WAITS={}, VICIOUS_PATCH_FIELDS={}) {}: "
        "exceptions a second by kind: {}; "
        "handler {:.3f} ms a second (longest one {:.1f} us since the start); memory queries a second {:.1f} (since the start {}); "
        "places: {}; {}; {}; refused: {}; first refused: {}; replacement room {:#x}, {} of {} bytes used",
        mode_name(patch_clzero_mode.load(std::memory_order_relaxed)), mode_name(patch_waits_mode.load(std::memory_order_relaxed)),
        mode_name(patch_fields_mode.load(std::memory_order_relaxed)), label, join(kinds), double(ticks) / tps * 1e3 / seconds,
        double(ticks_most.load(std::memory_order_relaxed)) / tps * 1e6,
        double(to.queries > from.queries ? to.queries - from.queries : 0) / seconds, to.queries,
        site_text(kSitesZero, "zeroing loops"), site_text(kSitesWait, "waits (monitorx/mwaitx)"),
        site_text(kSitesField, "field moves (extrq/insertq)"), join(refusals),
        join(first_refused), room_at.load(std::memory_order_relaxed),
        std::min(room_used.load(std::memory_order_relaxed), kRoomLen), kRoomLen);
}

// The general register of this number in `ctx`.
DWORD64* gpr(CONTEXT& ctx, int number) {
    switch (number) {
        case 0: return &ctx.Rax;
        case 1: return &ctx.Rcx;
        case 2: return &ctx.Rdx;
        case 3: return &ctx.Rbx;
        case 4: return &ctx.Rsp;
        case 5: return &ctx.Rbp;
        case 6: return &ctx.Rsi;
        case 7: return &ctx.Rdi;
        case 8: return &ctx.R8;
        case 9: return &ctx.R9;
        case 10: return &ctx.R10;
        case 11: return &ctx.R11;
        case 12: return &ctx.R12;
        case 13: return &ctx.R13;
        case 14: return &ctx.R14;
        case 15: return &ctx.R15;
        default: return nullptr;
    }
}

// The zeroing loop at ctx.Rip, `end` the address after its `jb`: runs it to
// its end, region by region, or until a line that may not be written or
// kZeroBudget; then Rip stays at the `clzero` and the loop goes on from
// there (with a fault of the processor's own at a line it may not write).
// False when not even the first line may be written.
bool zero(CONTEXT& ctx, uint64_t limit, uint64_t end) {
    uint64_t rax = ctx.Rax;
    bool have_flags = false;
    uint32_t flags = 0;
    uint64_t done_bytes = 0;
    bool done = false;
    while (done_bytes < kZeroBudget) {
        const uint64_t line = rax & ~(kLine - 1);
        uint64_t region_end = 0;
        bool held = false;
        if (!writable_end(line, region_end, held)) {
            // One line; the next asks again, the memory being open by then.
            if (!held || !zero_held(line)) break;
            region_end = line + kLine;
        }
        const uint64_t fits = (region_end > line ? region_end - line : 0) / kLine;
        const Run run = zero_loop_run(rax, limit, std::min(fits, (kZeroBudget - done_bytes) / kLine));
        const uint64_t bytes = run.iterations * kLine;
        // `run.iterations` lines from `line`'s, which fit in the writable
        // region that holds it.
        std::memset(reinterpret_cast<void*>(line), 0, size_t(bytes));
        done_bytes += bytes;
        rax = run.rax;
        flags = run.flags;
        have_flags = true;
        if (!run.more) {
            done = true;
            break;
        }
    }
    if (!have_flags) return false;
    zeroed.fetch_add(done_bytes, std::memory_order_relaxed);
    ctx.Rax = rax;
    ctx.EFlags = (ctx.EFlags & ~kArithmetic) | flags;
    if (done) ctx.Rip = end;
    return true;
}

// Does `op`'s work on `ctx`, `next` the address after it, `code` its bytes
// (the whole loop for Kind::ZeroLoop). False when it cannot be done (memory
// that may not be written), `ctx` then unchanged.
bool apply(CONTEXT& ctx, const Op& op, uint64_t next, const uint8_t* code, size_t code_len) {
    switch (op.kind) {
        case Kind::Clzero: {
            const uint64_t address = op.addr32 ? ctx.Rax & 0xffffffffull : ctx.Rax;
            const uint64_t line = address & ~(kLine - 1);
            uint64_t end = 0;
            bool held = false;
            if (writable_end(line, end, held)) {
                // The line lies in a region Windows said is writable (lines are
                // aligned, regions are whole pages).
                std::memset(reinterpret_cast<void*>(line), 0, kLine);
            } else if (!held || !zero_held(line)) {
                return false;
            }
            break;
        }
        case Kind::ZeroLoop: {
            const DWORD64* limit = gpr(ctx, op.limit);
            if (!limit) return false;
            // VICIOUS_PATCH_CLZERO: replaced by plain stores (1), the loop does
            // not fault again; this pass is still done here.
            switch (patch_clzero_mode.load(std::memory_order_relaxed)) {
                case kLive: patch_clzero(ctx.Rip, code, code_len); break;
                case kReport: site_seen(kSitesZero, ctx.Rip, clzero_refusal(ctx.Rip, code, code_len) < 0); break;
                default: break;
            }
            return zero(ctx, *limit, next);
        }
        case Kind::Rdpru: {
            // MPERF and APERF; any other register reads as zero.
            uint64_t value = 0;
            if (uint32_t(ctx.Rcx) <= 1) value = qpc();
            ctx.Rax = value & 0xffffffffull;
            ctx.Rdx = value >> 32;
            break;
        }
        case Kind::Rdpid: {
            const DWORD processor = GetCurrentProcessorNumber();
            DWORD64* r = gpr(ctx, op.reg);
            if (!r) return false;
            *r = processor;
            break;
        }
        case Kind::Monitorx:
        case Kind::Mwaitx:
            // VICIOUS_PATCH_WAITS: without a prefix (3 bytes) the instruction is
            // replaced by a wait for nothing, as the emulation is (1).
            switch (patch_waits_mode.load(std::memory_order_relaxed)) {
                case kLive: patch_wait(op.kind, ctx.Rip, code, code_len); break;
                case kReport: site_seen(kSitesWait, ctx.Rip, code_len == 3 && (ctx.Rip & 15) + 3 <= 16); break;
                default: break;
            }
            if (op.kind == Kind::Mwaitx) _mm_pause();
            break;
        case Kind::Clwb: {
            const size_t len = size_t(next > ctx.Rip ? next - ctx.Rip : 0);
            const bool replaced = jump_over(ctx.Rip, len);
            // One that stays faults at every execution, and the title writes
            // whole buffers back with a loop of them: the caller does such a
            // loop in one exception, so it is left to the caller wherever the
            // caller knows it: in its plain encoding, with enough of the page
            // left for the caller to read.
            if (!replaced && op.plain && kPage - (ctx.Rip & (kPage - 1)) >= kCallerReads) return false;
            break;
        }
        case Kind::Extrq: {
            field_met(op, ctx.Rip, code, code_len);
            M128A* xmm = ctx.FltSave.XmmRegisters;
            uint8_t len = op.field.len, index = op.field.index;
            if (!op.field.immediate) {
                if (op.field.reg < 0 || op.field.reg >= 16) return false;
                field_of(xmm[op.field.reg].Low, len, index);
            }
            if (op.dst < 0 || op.dst >= 16) return false;
            M128A& d = xmm[op.dst];
            d.Low = extrq(d.Low, len, index);
            d.High = 0;
            break;
        }
        case Kind::Insertq: {
            field_met(op, ctx.Rip, code, code_len);
            M128A* xmm = ctx.FltSave.XmmRegisters;
            if (op.src < 0 || op.src >= 16) return false;
            const M128A s = xmm[op.src];
            uint8_t len = op.field.len, index = op.field.index;
            if (!op.field.immediate) field_of(uint64_t(s.High), len, index);
            if (op.dst < 0 || op.dst >= 16) return false;
            M128A& d = xmm[op.dst];
            d.Low = insertq(d.Low, s.Low, len, index);
            d.High = 0;
            break;
        }
        case Kind::Replaced: return true;
        default: return false;
    }
    ctx.Rip = next;
    return true;
}

}  // namespace

int32_t emulate(CONTEXT& ctx) {
    const uint64_t rip = ctx.Rip;
    uint8_t bytes[kWindow] = {};
    const size_t room = size_t(std::min<uint64_t>(kPage - (rip & (kPage - 1)), kWindow));
    // `room` bytes from Rip stay inside its page, which the processor
    // fetched the instruction from.
    std::memcpy(bytes, reinterpret_cast<const void*>(rip), room);
    const bool live = patches_live();
    Decoded decoded = classify(bytes, room, rip, live);
    if (decoded.short_ && room < kWindow && next_page_readable(rip)) {
        // The rest of the window lies in the page after Rip's, which
        // Windows said is readable.
        std::memcpy(bytes, reinterpret_cast<const void*>(rip), kWindow);
        decoded = classify(bytes, kWindow, rip, live);
    }
    if (decoded.op.kind == Kind::None) return 0;
    // VICIOUS_PATCH_* set: the handler's time and the exceptions by kind.
    const bool counting = patches_counting();
    const uint64_t began = counting ? qpc() : 0;
    const size_t len = size_t(std::min<uint64_t>(decoded.next - rip, kWindow));
    if (!apply(ctx, decoded.op, decoded.next, bytes, len)) return 0;
    if (counting) {
        const uint64_t now = qpc();
        count_exception(decoded.op.kind, now > began ? now - began : 0);
    }
    const KindInfo k = kind_info(decoded.op.kind);
    if ((logged.fetch_or(k.bit, std::memory_order_relaxed) & k.bit) == 0)
        debug(std::format("console instruction: emulating {} at={:#x}", k.name, rip));
    const uint64_t count = emulated.fetch_add(1, std::memory_order_relaxed) + 1;
    if (count >= kReportFrom && std::has_single_bit(count))
        debug(std::format("console instructions emulated={} memory_queries={} zeroed_mib={}", count,
                          memory_queries.load(std::memory_order_relaxed), zeroed.load(std::memory_order_relaxed) >> 20));
    return -1;
}

}  // namespace vicious::loader::console

using namespace vicious::loader::console;

extern "C" void vicious_loader_on_memory_query(vicious_loader_memory_query_t tell) {
    vicious_loader_memory_query_t none = nullptr;
    told.compare_exchange_strong(none, tell, std::memory_order_release, std::memory_order_relaxed);
}

namespace {
void patches_at_exit() {
    try {
        log(vicious::loader::Level::Info, "console_insn", patches_line("at exit (whole run)", Snap::zero(), Snap::now()));
    } catch (...) {
    }
}
}  // namespace

// Reads the three switches (`report` or `1`; anything else is off) and, if
// one is set, starts the line written every 5 s in which such an instruction
// was met (and the one at exit); with
// VICIOUS_PATCH_CLZERO=1 or VICIOUS_PATCH_FIELDS=1 takes the room for the
// replacements' code within a near jump's reach of `image` (the title exe's base). Call once, before
// title code runs. Unset: nothing changes.
extern "C" void vicious_loader_patches_start(uintptr_t image) {
    using vicious::loader::Level;
    auto read = [](const char* name) {
        char value[16] = {};
        const DWORD n = GetEnvironmentVariableA(name, value, sizeof value);
        if (n == 0 || n >= sizeof value) return kOff;
        const std::string v(value, n);
        return v == "report" ? kReport : v == "1" ? kLive : kOff;
    };
    const uint8_t zero_mode = read("VICIOUS_PATCH_CLZERO"), waits = read("VICIOUS_PATCH_WAITS"),
                  fields = read("VICIOUS_PATCH_FIELDS");
    char own_text[4] = {};
    const DWORD own_len = GetEnvironmentVariableA("VICIOUS_OWN_WAITS", own_text, sizeof own_text);
    const bool own = waits == kLive && !(own_len == 1 && own_text[0] == '0') && waits_of_its_own();
    if (zero_mode == kOff && waits == kOff && fields == kOff) return;
    if (zero_mode == kLive || fields == kLive || own) {
        if (const uint64_t room = room_near(image))
            room_at.store(room, std::memory_order_relaxed);
        else
            log(Level::Warn, "console_insn",
                "console instruction patches: no room for the replacements' code near the title (refused, counted)");
    }
    if ((zero_mode == kLive || waits == kLive || fields == kLive) && !has_cx16())
        // The replacements need the 16-byte compare-exchange.
        log(Level::Warn, "console_insn",
            "console instruction patches: this processor lacks cmpxchg16b; nothing is replaced (refused, counted)");
    if (own) own_waits(image);
    patch_clzero_mode.store(zero_mode, std::memory_order_relaxed);
    patch_waits_mode.store(waits, std::memory_order_relaxed);
    patch_fields_mode.store(fields, std::memory_order_relaxed);
    ticks_per_second.store(qpf(), std::memory_order_relaxed);
    uint64_t unset = 0;
    start_ticks.compare_exchange_strong(unset, qpc(), std::memory_order_relaxed);
    try {
        std::thread([] {
            SetThreadDescription(GetCurrentThread(), L"vicious-console-patches");
            Snap since = Snap::now();
            for (;;) {
                Sleep(5000);
                const Snap now = Snap::now();
                // Nothing met since the last look (a processor that has these
                // instructions): nothing to say.
                if (!std::equal(now.kinds, now.kinds + kKinds, since.kinds) || now.queries != since.queries)
                    log(vicious::loader::Level::Info, "console_insn", patches_line("5 s", since, now));
                since = now;
            }
        }).detach();
    } catch (...) {
    }
    std::atexit(patches_at_exit);
    log(Level::Info, "console_insn",
        std::format("console instruction patches: on clzero=\"{}\" waits=\"{}\" fields=\"{}\" room={:#x}",
                    mode_name(zero_mode), mode_name(waits), mode_name(fields), room_at.load(std::memory_order_relaxed)));
}
