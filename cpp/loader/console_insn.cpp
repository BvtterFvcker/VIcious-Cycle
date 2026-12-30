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
// Those the processor lacks are replaced in the title's code before any of it
// runs, so that they never fault: `monitorx` and `mwaitx` by a no-op and
// `pause` (VICIOUS_PATCH_WAITS), or by the processor's own waits where it has
// WAITPKG (VICIOUS_OWN_WAITS=0: not), the zeroing loops by a jump to the same
// loop with plain stores (VICIOUS_PATCH_CLZERO), `extrq` and `insertq` with
// immediates by a jump to the same field move in SSE2 code
// (VICIOUS_PATCH_FIELDS), `clwb` by a jump over it. Each switch: 0 not, 1
// where the processor lacks the instruction, `always` on any (a test of what
// stands in their place). Never later: a thread that faults on an instruction
// while another writes over it can meet a second fault that neither the old
// bytes nor the new raise. What the walk does not know is emulated at every
// fault. See vicious_loader_patches_start.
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

Decoded classify(const uint8_t* bytes, size_t len, uint64_t ip) {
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
            }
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
// A thread is replacing code (jump_over).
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

// The kinds of Op, in kind_info's bit order.
constexpr size_t kKinds = 10;
constexpr const char* kKindNames[kKinds] = {"clzero", "clzero loop", "rdpru", "rdpid", "monitorx", "mwaitx", "clwb",
                                            "extrq", "insertq", "replaced meanwhile"};
// Exceptions emulated by kind, and the handler's ticks for them.
std::atomic<uint64_t> by_kind[kKinds]{}, ticks_by_kind[kKinds]{};
// The longest one exception took, in ticks.
std::atomic<uint64_t> ticks_most{0};
std::atomic<uint64_t> ticks_per_second{1};
// When the walk was done (the whole run's line counts from it); 0: not yet.
std::atomic<uint64_t> start_ticks{0};

void count_exception(Kind k, uint64_t ticks) {
    const size_t i = std::min<size_t>(size_t(std::countr_zero(kind_info(k).bit)), kKinds - 1);
    by_kind[i].fetch_add(1, std::memory_order_relaxed);
    ticks_by_kind[i].fetch_add(ticks, std::memory_order_relaxed);
    uint64_t most = ticks_most.load(std::memory_order_relaxed);
    while (ticks > most && !ticks_most.compare_exchange_weak(most, ticks, std::memory_order_relaxed)) {
    }
}

// Room for the stubs within a near jump of the title's code: its address
// (0: none) and the bytes handed out, kStubSlot at a time.
uint64_t room_at = 0, room_used = 0;
constexpr uint64_t kRoomLen = 64 << 10;

// Memory for code within reach of a `jmp rel32` at `at`, executable and
// writable.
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

// `jmp rel32` at `at` to `to`, if it reaches.
bool jump(uint64_t at, uint64_t to, uint8_t out[5]) {
    const int64_t rel = int64_t(to) - int64_t(at + 5);
    if (rel < INT32_MIN || rel > INT32_MAX) return false;
    const int32_t r = int32_t(rel);
    out[0] = 0xe9;
    std::memcpy(out + 1, &r, 4);
    return true;
}

}  // namespace

// The two forms: `clzero`, `add rax, 40h`, `cmp rax, end`, `jb` back; and
// `mov rax, p`, `add p, 40h`, `clzero`, `cmp p, end`, `jb` back.
size_t zeroing_loop(const uint8_t* q, size_t len) {
    static constexpr uint8_t line[3] = {0x0f, 0x01, 0xfc};
    if (len >= 12 && std::memcmp(q, line, 3) == 0) {
        const bool add = q[3] == 0x48 && q[4] == 0x83 && q[5] == 0xc0 && q[6] == 0x40;
        // `48|4c 39 /r`, its first operand RAX, its second not.
        const bool cmp = (q[7] == 0x48 || q[7] == 0x4c) && q[8] == 0x39 && (q[9] & 0xc7) == 0xc0 && !(q[7] == 0x48 && q[9] == 0xc0);
        return add && cmp && q[10] == 0x72 && q[11] == 0xf4 ? 12 : 0;
    }
    if (len >= 15 && std::memcmp(q + 7, line, 3) == 0) {
        // The pointer's number in each: `REX 89 /r` to RAX, `REX 83 /0`, `REX 39 /r`'s first operand.
        const int moved = (q[0] & 4) << 1 | (q[2] >> 3 & 7), added = (q[3] & 1) << 3 | (q[5] & 7);
        const int compared = (q[10] & 1) << 3 | (q[12] & 7), end = (q[10] & 4) << 1 | (q[12] >> 3 & 7);
        const bool mov = (q[0] & 0xfb) == 0x48 && q[1] == 0x89 && (q[2] & 0xc7) == 0xc0;
        const bool add = (q[3] & 0xfe) == 0x48 && q[4] == 0x83 && (q[5] & 0xf8) == 0xc0 && q[6] == 0x40;
        const bool cmp = (q[10] & 0xfa) == 0x48 && q[11] == 0x39 && (q[12] & 0xc0) == 0xc0;
        const bool one = moved == added && added == compared && moved != 0 && moved != 4 && end != 0 && end != moved;
        return mov && add && cmp && one && q[13] == 0x72 && q[14] == 0xf1 ? 15 : 0;
    }
    return 0;
}

bool zeroing_stub(const uint8_t* loop, size_t len, uint64_t at, uint64_t stub, uint8_t code[kStubSlot], size_t& n) {
    if (zeroing_loop(loop, len) != len || len == 0) return false;
    std::memset(code, 0xcc, kStubSlot);
    n = 0;
    auto put = [&](const uint8_t* bytes, size_t count) {
        std::memcpy(code + n, bytes, count);
        n += count;
    };
    // What stands before the `clzero`, then the line it zeroes, RCX borrowed
    // (the `cmp` behind sets every flag anew), then what stands behind it.
    const size_t line_at = len == 15 ? 7 : 0;
    put(loop, line_at);
    static constexpr uint8_t to_line[] = {0x51, 0x48, 0x89, 0xc1, 0x48, 0x83, 0xe1, 0xc0};  // push rcx; mov rcx, rax; and rcx, -64
    put(to_line, sizeof to_line);
    for (uint8_t k = 0; k < 8; ++k) {
        const uint8_t store[8] = {0x48, 0xc7, 0x41, uint8_t(k * 8), 0, 0, 0, 0};  // mov qword [rcx + 8k], 0
        put(store, sizeof store);
    }
    static constexpr uint8_t back_rcx = 0x59;  // pop rcx
    put(&back_rcx, 1);
    put(loop + line_at + 3, len - line_at - 5);
    const uint8_t again[2] = {0x72, uint8_t(int8_t(-int64_t(n) - 2))};  // jb the stub's start
    put(again, 2);
    uint8_t on[5];
    if (!jump(stub + n, at + len, on)) return false;
    put(on, 5);
    return true;
}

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

// The console's instructions this processor has, and its own waits (WAITPKG).
struct Processor {
    bool clzero = false, waits = false, fields = false, clwb = false, own_waits = false;
    Processor() {
        int r[4];
        __cpuid(r, 0x80000000);
        const uint32_t most = uint32_t(r[0]);
        if (most >= 0x80000001u) {
            __cpuid(r, 0x80000001);
            fields = (r[2] >> 6) & 1;
            waits = (r[2] >> 29) & 1;
        }
        if (most >= 0x80000008u) {
            __cpuid(r, 0x80000008);
            clzero = r[1] & 1;
        }
        __cpuid(r, 0);
        if (r[0] >= 7) {
            __cpuidex(r, 7, 0);
            clwb = (r[1] >> 24) & 1;
            own_waits = (r[2] >> 5) & 1;
        }
    }
};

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

// Whether an instruction starts at `at`: decoded from the start of the function
// that holds it (the image's own table of them), or, for one that is in no
// table, from the last 16-byte line behind padding.
bool instruction_at(uintptr_t image, uint64_t at) {
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + uint32_t(reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew));
    const IMAGE_DATA_DIRECTORY& table = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    const auto* first = reinterpret_cast<const RUNTIME_FUNCTION*>(image + table.VirtualAddress);
    const auto* last = first + table.Size / sizeof(RUNTIME_FUNCTION);
    const uint32_t rva = uint32_t(at - image);
    const auto* f = std::upper_bound(first, last, rva, [](uint32_t v, const RUNTIME_FUNCTION& e) { return v < e.BeginAddress; });
    uint64_t from = 0;
    if (f != first && rva < f[-1].EndAddress)
        from = image + f[-1].BeginAddress;
    else
        for (uint64_t line = at & ~15ull; line > image + kPage && at - line < 0x1000 && from == 0; line -= 16)
            if (*reinterpret_cast<const uint8_t*>(line - 1) == 0xcc) from = line;
    if (from == 0) return false;
    while (from < at) {
        const Insn ins = decode(reinterpret_cast<const uint8_t*>(from), size_t(at - from) + 15, from);
        if (!ins.ok()) return false;
        from += ins.len();
    }
    return from == at;
}

// A place in the title's code to replace, and what stands there.
struct Place {
    uint64_t at;
    size_t len;
    Op op;
};
struct Places {
    std::vector<Place> loops, arms, waits, fields, write_backs;
};

// Every one of them in the code of the image at `image`. All hold a 0f byte,
// which the walk goes by.
Places places_of(uintptr_t image) {
    Places found;
    static constexpr uint8_t arm[kArmSeen] = {0x31, 0xc9, 0x31, 0xd2, 0x0f, 0x01, 0xfa, 0x48, 0x8b, 0x17};
    static constexpr uint8_t wait[kWaitSeen] = {0xb9, 0x02, 0x00, 0x00, 0x00, 0x31, 0xc0, 0x0f, 0x01, 0xfb, 0x48, 0x8b, 0x17};
    for (const auto& [start, len] : code_of(image)) {
        if (len < 64) continue;
        const auto* p = reinterpret_cast<const uint8_t*>(start) + 16;
        const auto* end = reinterpret_cast<const uint8_t*>(start) + len - 16;
        for (const uint8_t* q = p; q < end; ++q) {
            q = static_cast<const uint8_t*>(std::memchr(q, 0x0f, size_t(end - q)));
            if (!q) break;
            const uint64_t at = uint64_t(uintptr_t(q));
            if (q[1] == 0x01 && q[2] == 0xfc) {
                if (zeroing_loop(q, 12) == 12) found.loops.push_back({at, 12, {}});
                else if (zeroing_loop(q - 7, 15) == 15) found.loops.push_back({at - 7, 15, {}});
            } else if (q[1] == 0x01 && q[2] == 0xfa) {
                if (std::memcmp(q - 4, arm, kArmSeen) == 0) found.arms.push_back({at - 4, kArmLen, {}});
            } else if (q[1] == 0x01 && q[2] == 0xfb) {
                if (std::memcmp(q - 7, wait, kWaitSeen) == 0) found.waits.push_back({at - 7, kWaitLen, {}});
            } else if (q[1] == 0x78 || q[1] == 0xae) {
                // `66|f2 [REX] 0f 78 /r ib ib` and `66 [REX] 0f ae /6`.
                const uint64_t from = at - ((q[-1] & 0xf0) == 0x40 ? 2 : 1);
                const uint8_t prefix = *reinterpret_cast<const uint8_t*>(from);
                if (prefix != 0x66 && !(prefix == 0xf2 && q[1] == 0x78)) continue;
                const Decoded d = classify(reinterpret_cast<const uint8_t*>(from), 15, from);
                const bool field = (d.op.kind == Kind::Extrq || d.op.kind == Kind::Insertq) && d.op.field.immediate;
                if ((!field && d.op.kind != Kind::Clwb) || !instruction_at(image, from)) continue;
                (field ? found.fields : found.write_backs).push_back({from, size_t(d.next - from), d.op});
            }
        }
    }
    return found;
}

// The next stub's place (0: none left).
uint64_t next_stub() {
    if (room_at == 0 || room_used + kStubSlot > kRoomLen) return 0;
    return room_at + std::exchange(room_used, room_used + kStubSlot);
}

// A jump at `at` to the code `code`, `n` bytes made for `stub`.
bool lead_to(uint64_t at, uint64_t stub, const uint8_t* code, size_t n) {
    uint8_t to[kJumpLen];
    if (!jump(at, stub, to)) return false;
    std::memcpy(reinterpret_cast<void*>(stub), code, n);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(stub), n);
    return write_early(at, to, kJumpLen);
}

size_t replace_loops(const std::vector<Place>& places) {
    size_t done = 0;
    for (const Place& p : places) {
        uint8_t code[kStubSlot];
        size_t n = 0;
        const uint64_t stub = next_stub();
        done += stub != 0 && zeroing_stub(reinterpret_cast<const uint8_t*>(p.at), p.len, p.at, stub, code, n) && lead_to(p.at, stub, code, n);
    }
    return done;
}

size_t replace_fields(const std::vector<Place>& places) {
    size_t done = 0;
    for (const Place& p : places) {
        uint8_t code[kStubSlot];
        size_t n = 0;
        // (The jump lies inside the instruction's own six bytes or more.)
        const uint64_t stub = p.len >= 6 ? next_stub() : 0;
        done += stub != 0 && field_stub(p.op, stub, p.at + p.len, code, n) && lead_to(p.at, stub, code, n);
    }
    return done;
}

size_t replace_write_backs(const std::vector<Place>& places) {
    size_t done = 0;
    for (const Place& p : places) {
        const uint8_t over[2] = {0xeb, uint8_t(p.len - 2)};
        done += write_early(p.at, over, sizeof over);
    }
    return done;
}

// The timed waits: no wait at all (a no-op, `pause`), or this processor's
// `own`. Its wait rests only on an address armed by its own instruction, so
// the waits go in once every arming has; else the title's own are emulated.
size_t replace_waits(const Places& places, bool own) {
    size_t armed = 0, waiting = 0;
    static constexpr uint8_t none[3] = {0x0f, 0x1f, 0x00}, pause[3] = {0xf3, 0x90, 0x90};
    for (const Place& p : places.arms) {
        uint8_t arm[kArmLen];
        armed += own ? wait_arm(reinterpret_cast<const uint8_t*>(p.at), arm) && write_early(p.at, arm, kArmLen)
                     : write_early(p.at + 4, none, sizeof none);
    }
    for (const Place& p : places.waits) {
        if (!own) {
            waiting += write_early(p.at + 7, pause, sizeof pause);
        } else if (armed != 0 && armed == places.arms.size()) {
            uint8_t to[kJumpLen], code[kStubSlot];
            size_t n = 0;
            const uint64_t stub = next_stub();
            waiting += stub != 0 && wait_stub(reinterpret_cast<const uint8_t*>(p.at), p.at, stub, to, code, n) && lead_to(p.at, stub, code, n);
        }
    }
    return armed + waiting;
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

// The line, every 5 s with something to say and at exit.
std::string faults_line(const char* label, const Snap& from, const Snap& to) {
    const double tps = double(std::max<uint64_t>(ticks_per_second.load(std::memory_order_relaxed), 1));
    const double seconds = std::max((to.at > from.at ? to.at - from.at : 0) / tps, 1e-3);
    std::vector<std::string> kinds;
    uint64_t ticks = 0;
    for (size_t i = 0; i < kKinds; ++i) {
        if (to.kinds[i] > from.kinds[i])
            kinds.push_back(std::format("{} {:.0f}", kKindNames[i], double(to.kinds[i] - from.kinds[i]) / seconds));
        ticks += to.ticks[i] > from.ticks[i] ? to.ticks[i] - from.ticks[i] : 0;
    }
    return std::format(
        "console instructions emulated {}: exceptions a second by kind: {}; handler {:.3f} ms a second (longest one {:.1f} us "
        "since the start); memory queries a second {:.1f} (since the start {})",
        label, join(kinds), double(ticks) / tps * 1e3 / seconds,
        double(ticks_most.load(std::memory_order_relaxed)) / tps * 1e6,
        double(to.queries > from.queries ? to.queries - from.queries : 0) / seconds, to.queries);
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

// Does `op`'s work on `ctx`, `next` the address after it. False when it cannot
// be done (memory that may not be written), `ctx` then unchanged.
bool apply(CONTEXT& ctx, const Op& op, uint64_t next) {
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
    Decoded decoded = classify(bytes, room, rip);
    if (decoded.short_ && room < kWindow && next_page_readable(rip)) {
        // The rest of the window lies in the page after Rip's, which
        // Windows said is readable.
        std::memcpy(bytes, reinterpret_cast<const void*>(rip), kWindow);
        decoded = classify(bytes, kWindow, rip);
    }
    if (decoded.op.kind == Kind::None) return 0;
    const uint64_t began = qpc();
    if (!apply(ctx, decoded.op, decoded.next)) return 0;
    const uint64_t now = qpc();
    count_exception(decoded.op.kind, now > began ? now - began : 0);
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
        log(vicious::loader::Level::Info, "console_insn", faults_line("at exit (whole run)", Snap::zero(), Snap::now()));
    } catch (...) {
    }
}
}  // namespace

// Replaces the console's instructions this processor lacks in the code of
// `image` (the title exe's base) and starts the line written every 5 s in which
// one was emulated all the same (and the one at exit). Called once, before
// title code runs.
extern "C" void vicious_loader_patches_start(uintptr_t image) {
    using vicious::loader::Level;
    static const Processor has;
    // Whether to replace what the processor has or lacks (the switch's words at
    // the head of this file).
    const auto wanted = [](const char* name, bool lacks) {
        char value[16] = {};
        const DWORD n = GetEnvironmentVariableA(name, value, sizeof value);
        const std::string v(value, n < sizeof value ? n : 0);
        return v == "always" || (lacks && v != "0");
    };
    const bool loops = wanted("VICIOUS_PATCH_CLZERO", !has.clzero), waits = wanted("VICIOUS_PATCH_WAITS", !has.waits),
               fields = wanted("VICIOUS_PATCH_FIELDS", !has.fields), write_backs = !has.clwb;
    if (loops || waits || fields || write_backs) {
        const uint64_t began = qpc();
        const Places places = places_of(image);
        room_at = room_near(image);
        const bool own = waits && has.own_waits && !has.waits && wanted("VICIOUS_OWN_WAITS", true);
        const auto said = [](const char* what, bool on, size_t done, size_t of) {
            return on ? std::format("{} of {} {}", done, of, what) : std::format("no {}", what);
        };
        const std::string zeroing = said("zeroing loops", loops, loops ? replace_loops(places.loops) : 0, places.loops.size());
        const std::string waiting = said(own ? "timed waits (by the processor's own)" : "timed waits", waits, waits ? replace_waits(places, own) : 0,
                                         places.arms.size() + places.waits.size());
        const std::string moves = said("field moves", fields, fields ? replace_fields(places.fields) : 0, places.fields.size());
        const std::string backs = said("write-backs", write_backs, write_backs ? replace_write_backs(places.write_backs) : 0,
                                       places.write_backs.size());
        log(Level::Info, "console_insn",
            std::format("console instructions replaced before the game's code runs, in {:.0f} ms: {}, {}, {}, {}; what is left is "
                        "emulated",
                        double(qpc() - began) * 1e3 / double(qpf()), zeroing, waiting, moves, backs));
    }
    ticks_per_second.store(qpf(), std::memory_order_relaxed);
    start_ticks.store(qpc(), std::memory_order_relaxed);
    try {
        std::thread([] {
            SetThreadDescription(GetCurrentThread(), L"vicious-console-insn");
            Snap since = Snap::now();
            for (;;) {
                Sleep(5000);
                const Snap now = Snap::now();
                // Nothing met since the last look (a processor that has these
                // instructions): nothing to say.
                if (!std::equal(now.kinds, now.kinds + kKinds, since.kinds) || now.queries != since.queries)
                    log(vicious::loader::Level::Info, "console_insn", faults_line("in 5 s", since, now));
                since = now;
            }
        }).detach();
    } catch (...) {
    }
    std::atexit(patches_at_exit);
}
