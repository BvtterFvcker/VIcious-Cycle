// The title's own CPU work made cheaper at load. Each piece has its own
// switch and is placed only on the build its addresses are for, where every
// byte it relies on is as expected; anything else is left as the title has
// it and said in the log.
//
// - Pipeline lookups (VICIOUS_PIPELINE_LOOKUP_CACHE, on unless 0): for every
//   draw the title looks its pipeline up at title+0xb5a5d0, hashing the
//   draw's description (CityHash128) and reading a table all the recording
//   threads share under one lock. Each thread keeps the answers it got in a
//   cache of its own (128 sets of two), keyed by the words the title hashes.
//   The cache is dropped when the table is resized or moved and every 128
//   frames; until frames are counted (frame()) every call goes through.
// - Counter loops (VICIOUS_COUNTER_LOCK_ADD, on unless 0): the retry loops
//   that add or take 0x4000000 from a graphics context's counter with
//   `lock cmpxchg` add once: one `lock add` where nothing after the loop
//   reads the registers or flags the loop left (dead_after, every path
//   followed), else an exact equal (`lock xadd` and moves) that leaves them
//   all as the loop did.
// - Divide by four (VICIOUS_DIVIDE_SHIFT, on unless 0): in the function at
//   title+0x4d9f200 a 64-bit `div` by a size that is always 4 (format 0x27,
//   32 bits a texel): the call that looks the size up goes, the divisor set
//   in its room; the `div` becomes a shift where that is exact (RDX cleared
//   and RAX 32 bits before it, the remainder and divisor not read after),
//   else it stays.
// - Slot scan (VICIOUS_SLOT_SCAN, on unless 0; processors with AVX2): the
//   render thread's pass over the graphics context's 2,248 mostly empty
//   slots (title+0x4da9ec0) tests sixteen at a time.
// - Tangent (VICIOUS_FAST_TAN=1; off unless asked): the title's tanf import
//   answered by a rational approximation within half a unit in the last
//   place (finite inputs up to 1e5; the import's own for the rest).
#include "app/titlecpu.h"

#include <windows.h>

#include <immintrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include "app/image.h"
#include "bridge/loader.h"
#include "bridge/simd.h"
#include "hle/common.h"
#include "loader/decode.h"

namespace vicious::app::titlecpu {

namespace {

using hle::hex;
using hle::Level;
using loader::Flow;
using loader::Insn;

constexpr std::string_view TARGET = "app_titlecpu";

// The build every address below is for.
constexpr std::string_view BUILD = "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93";

void info(const std::string& text) { hle::log(Level::Info, TARGET, text); }
void warn(const std::string& text) { hle::log(Level::Warn, TARGET, text); }

// On unless the switch says 0 (false, off, no).
bool on_unless_off(const char* name) {
    const std::optional<std::string> v = hle::env_trimmed(name);
    return !v || !(*v == "0" || *v == "false" || *v == "off" || *v == "no");
}

// On only when the switch says 1 (true, on, yes).
bool on_when_asked(const char* name) {
    const std::optional<std::string> v = hle::env_trimmed(name);
    return v && (*v == "1" || *v == "true" || *v == "on" || *v == "yes");
}

template <class T>
T read(uintptr_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof v);
    return v;
}

template <class T>
T read_volatile(uintptr_t at) {
    return *reinterpret_cast<const volatile T*>(at);
}

// Writes `now` over `old` at `at` (the same length); empty, or why not.
std::string patch(uintptr_t at, const uint8_t* old, const uint8_t* now, size_t len) {
    uintptr_t value = 0;
    const int32_t code = vicious_loader_patch(at, old, len, now, len, &value);
    return code == 0 ? std::string() : hle::detour_error_text(code, value);
}

// `hook` in place of the function at `target`, whose first bytes are
// `entry` (no RIP-relative operand among them); the function as it was in
// `original`. Empty, or why not.
std::string detour(uintptr_t target, const uint8_t* entry, size_t len, uintptr_t hook,
                   std::atomic<uintptr_t>& original) {
    uintptr_t value = 0;
    const int32_t code = vicious_loader_detour(target, entry, len, nullptr, 0, hook,
                                               reinterpret_cast<uintptr_t*>(&original), &value);
    return code == 0 ? std::string() : hle::detour_error_text(code, value);
}

std::atomic<uintptr_t> BASE{0};

// ---- functions, from the image's .pdata ----

struct Function {
    uint32_t begin = 0, end = 0;
};

// Every function the exception table names inside .text, by start.
std::vector<Function> functions(uintptr_t base, const Section& text, const Section& pdata) {
    std::vector<Function> out;
    out.reserve(pdata.size / 12);
    for (size_t o = 0; o + 12 <= pdata.size; o += 12) {
        const uint32_t b = read<uint32_t>(base + pdata.rva + o);
        const uint32_t e = read<uint32_t>(base + pdata.rva + o + 4);
        if (e > b && b >= text.rva && e <= text.rva + text.size) out.push_back({b, e});
    }
    std::sort(out.begin(), out.end(), [](const Function& a, const Function& b) { return a.begin < b.begin; });
    return out;
}

// The function holding `rva`, if the table names one.
std::optional<Function> function_at(const std::vector<Function>& fs, uint32_t rva) {
    auto it = std::upper_bound(fs.begin(), fs.end(), rva, [](uint32_t r, const Function& f) { return r < f.begin; });
    if (it == fs.begin()) return std::nullopt;
    --it;
    if (rva >= it->begin && rva < it->end) return *it;
    return std::nullopt;
}

// ---- what code after a change reads ----

constexpr uint32_t STATUS = ZYDIS_CPUFLAG_CF | ZYDIS_CPUFLAG_PF | ZYDIS_CPUFLAG_AF | ZYDIS_CPUFLAG_ZF |
                            ZYDIS_CPUFLAG_SF | ZYDIS_CPUFLAG_OF;
constexpr uint32_t RAX = 1u << 0, RCX = 1u << 1, RDX = 1u << 2;
// The registers a call may change (Windows x64) and those it may read as
// arguments.
constexpr uint32_t CALL_CHANGES = RAX | RCX | RDX | (1u << 8) | (1u << 9) | (1u << 10) | (1u << 11);
constexpr uint32_t CALL_READS = RCX | RDX | (1u << 8) | (1u << 9);

// A general register's number by its 64-bit register (RAX 0 to R15 15), or -1.
int gpr(ZydisRegister r) {
    if (r == ZYDIS_REGISTER_NONE) return -1;
    return loader::gpr_number(ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LONG_64, r));
}

// From `ip` on, along every path control may take (relative jumps followed,
// both sides of a conditional one; at most `budget` instructions in all, all
// inside [lo, hi)): whether each register in `regs` (bits by number) and,
// with `flags`, the status flags are written before anything reads them. An
// instruction whose address is in `skip` counts as none. A partial write of a
// register still held, an indirect branch while anything is held, leaving
// [lo, hi) or running out of budget: no. A return reads RAX only; a call
// reads its argument registers and leaves the ones it may change, and the
// flags, written. `read_at`, when given, gets the address of the first
// instruction found reading what is held (0 when the answer is no for
// another reason).
bool dead_after(uint64_t ip, uint64_t lo, uint64_t hi, uint32_t regs, bool flags,
                const std::vector<uint64_t>& skip = {}, int budget = 4096, uint64_t* read_at = nullptr) {
    struct State {
        uint64_t ip;
        uint32_t regs;
        bool flags;
    };
    std::vector<State> work{{ip, regs, flags}};
    // A state already checked from an address: met again (a loop), it holds.
    std::unordered_map<uint64_t, std::vector<std::pair<uint32_t, bool>>> seen;
    if (read_at) *read_at = 0;
    while (!work.empty()) {
        State st = work.back();
        work.pop_back();
        for (;;) {
            if (!st.regs && !st.flags) break;
            if (--budget < 0) return false;
            if (st.ip < lo || st.ip >= hi) return false;
            auto& at = seen[st.ip];
            if (std::find(at.begin(), at.end(), std::pair{st.regs, st.flags}) != at.end()) break;
            at.emplace_back(st.regs, st.flags);
            const Insn in =
                loader::decode(reinterpret_cast<const uint8_t*>(st.ip), size_t(std::min<uint64_t>(15, hi - st.ip)), st.ip);
            if (!in.ok()) return false;
            if (std::find(skip.begin(), skip.end(), st.ip) != skip.end()) {
                st.ip = in.next();
                continue;
            }
            uint32_t reads = 0, writes = 0;
            bool partial = false;
            // `xor r, r` and `sub r, r` read nothing.
            const bool zeroing = (in.mnemonic() == ZYDIS_MNEMONIC_XOR || in.mnemonic() == ZYDIS_MNEMONIC_SUB) &&
                                 in.i.operand_count_visible == 2 && in.op[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                                 in.op[1].type == ZYDIS_OPERAND_TYPE_REGISTER && in.op[0].reg.value == in.op[1].reg.value;
            for (size_t k = 0; k < in.i.operand_count; ++k) {
                const ZydisDecodedOperand& o = in.op[k];
                if (o.type == ZYDIS_OPERAND_TYPE_REGISTER) {
                    const int n = gpr(o.reg.value);
                    if (n < 0) continue;
                    if ((o.actions & ZYDIS_OPERAND_ACTION_MASK_READ) && !zeroing) reads |= 1u << n;
                    if (o.actions & ZYDIS_OPERAND_ACTION_MASK_WRITE) {
                        // A 32-bit write clears the upper half; 8 and 16 bits keep it.
                        if (ZydisRegisterGetWidth(ZYDIS_MACHINE_MODE_LONG_64, o.reg.value) >= 32)
                            writes |= 1u << n;
                        else if (st.regs & (1u << n))
                            partial = true;
                    }
                } else if (o.type == ZYDIS_OPERAND_TYPE_MEMORY) {
                    for (const ZydisRegister r : {o.mem.base, o.mem.index}) {
                        const int n = gpr(r);
                        if (n >= 0) reads |= 1u << n;
                    }
                }
            }
            const ZydisAccessedFlags* f = in.i.cpu_flags;
            if ((reads & st.regs) || partial || (st.flags && f && (f->tested & STATUS))) {
                if (read_at) *read_at = st.ip;
                return false;
            }
            st.regs &= ~writes;
            if (st.flags && f && ((f->modified | f->set_0 | f->set_1 | f->undefined) & STATUS) == STATUS)
                st.flags = false;
            bool ended = false;
            switch (loader::flow(in)) {
                case Flow::Next:
                    st.ip = in.next();
                    break;
                case Flow::Branch:
                    st.ip = in.near_target();
                    break;
                case Flow::ConditionalBranch:
                    work.push_back({in.near_target(), st.regs, st.flags});
                    st.ip = in.next();
                    break;
                case Flow::Return:
                    if (st.regs & RAX) {
                        if (read_at) *read_at = st.ip;
                        return false;
                    }
                    ended = true;
                    break;
                case Flow::Call:
                case Flow::IndirectCall:
                    if (st.regs & CALL_READS) {
                        if (read_at) *read_at = st.ip;
                        return false;
                    }
                    st.regs &= ~CALL_CHANGES;
                    st.flags = false;
                    st.ip = in.next();
                    break;
                default:
                    return false;
            }
            if (ended) break;
        }
    }
    return true;
}

// ---- pipeline lookups ----

constexpr uint32_t LOOKUP = 0xb5a5d0;
// push r15; push r14; push r13
constexpr uint8_t LOOKUP_ENTRY[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55};
// The 16 bits the lookup reads in place of the description's bytes 0x12-0x13
// when its byte 0x1f is 0.
constexpr uint32_t LOOKUP_FALLBACK = 0x9dd6f40;
// The shared table's capacity (32 bits) and data (a pointer).
constexpr uint32_t TABLE_CAPACITY = 0x75d5ad8;
constexpr uint32_t TABLE_DATA = 0x75d5ae0;

constexpr size_t SETS = 128;

std::atomic<uintptr_t> LOOKUP_ORIGINAL{0};
// Frames counted by frame(); 1 until the first.
std::atomic<uint64_t> FRAMES{1};

struct Entry {
    uint64_t k0, k1, k2;
    uintptr_t pipeline;
    uint64_t tag;
};

// One recording thread's answers. An entry counts while its tag is the
// cache's; the tag moves on when the table or the 128-frame bucket changes.
struct Cache {
    Entry sets[SETS][2];
    uint8_t next[SETS];  // the way the next answer of a set goes in
    uintptr_t table;
    uint32_t capacity;
    uint64_t bucket;
    uint64_t tag;
    bool ready;
};

thread_local Cache* CACHE = nullptr;

uint64_t tag_for(Cache& c, uintptr_t table, uint32_t capacity, uint64_t bucket) {
    if (!c.ready || c.table != table || c.capacity != capacity || c.bucket != bucket) {
        c.ready = true;
        c.table = table;
        c.capacity = capacity;
        c.bucket = bucket;
        if (++c.tag == 0) {
            for (auto& set : c.sets) set[0].tag = set[1].tag = 0;
            c.tag = 1;
        }
    }
    return c.tag;
}

size_t set_of(uint64_t k0, uint64_t k1, uint64_t k2) {
    uint64_t h = k0 ^ (k1 * 0x9e3779b97f4a7c15ull) ^ (k2 * 0xbf58476d1ce4e5b9ull);
    h ^= h >> 32;
    h ^= h >> 16;
    return size_t(h) & (SETS - 1);
}

using Lookup = uintptr_t (*)(const uint8_t*, uint8_t);

// In place of the title's lookup(description, compile now).
uintptr_t lookup(const uint8_t* desc, uint8_t compile_now) {
    const auto original = reinterpret_cast<Lookup>(LOOKUP_ORIGINAL.load(std::memory_order_acquire));
    if (!desc) return original(desc, compile_now);
    const uintptr_t d = reinterpret_cast<uintptr_t>(desc);
    const uintptr_t program = read<uintptr_t>(d);
    if (!program) return original(desc, compile_now);
    // The title hashes the vertex layout too when the description has one
    // and the program's flags at +0x56 lack 0x10: those go through.
    if (read<uintptr_t>(d + 8) != 0) {
        const uintptr_t program8 = read<uintptr_t>(program + 8);
        if (program8 && (read<uint8_t>(program8 + 0x56) & 0x10) == 0) return original(desc, compile_now);
    }
    const uint64_t frames = FRAMES.load(std::memory_order_relaxed);
    if (frames <= 1) return original(desc, compile_now);
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    const uint64_t k0 = read<uint64_t>(program + 0x68);
    uint64_t k1 = read<uint64_t>(d + 0x10);
    const uint64_t k2 = read<uint64_t>(d + 0x18);
    // The title masks the byte at +0x15 with 0x7f.
    k1 &= ~(uint64_t(0x80) << 40);
    // And reads the fallback in place of +0x12..+0x13 when +0x1f is 0.
    if (uint8_t(k2 >> 56) == 0) {
        const uint64_t fallback = read_volatile<uint16_t>(base + LOOKUP_FALLBACK);
        k1 = (k1 & ~uint64_t(0xFFFF0000)) | (fallback << 16);
    }
    const uint32_t capacity = read_volatile<uint32_t>(base + TABLE_CAPACITY);
    const uintptr_t table = read_volatile<uintptr_t>(base + TABLE_DATA);
    if (capacity == 0 || table == 0) return original(desc, compile_now);
    if (!CACHE) CACHE = new Cache{};
    Cache& c = *CACHE;
    const uint64_t bucket = frames >> 7;
    const size_t set = set_of(k0, k1, k2);
    {
        const uint64_t tag = tag_for(c, table, capacity, bucket);
        for (size_t way = 0; way < 2; ++way) {
            const Entry& e = c.sets[set][way];
            if (e.tag == tag && e.k0 == k0 && e.k1 == k1 && e.k2 == k2) {
                c.next[set] = uint8_t(way ^ 1);
                return e.pipeline;
            }
        }
    }
    const uintptr_t pipeline = original(desc, compile_now);
    if (pipeline != 0) {
        // The call may have grown or moved the table.
        const uint32_t capacity_now = read_volatile<uint32_t>(base + TABLE_CAPACITY);
        const uintptr_t table_now = read_volatile<uintptr_t>(base + TABLE_DATA);
        if (capacity_now != 0 && table_now != 0) {
            const uint64_t tag = tag_for(c, table_now, capacity_now, bucket);
            const size_t way = c.next[set] & 1;
            c.sets[set][way] = Entry{k0, k1, k2, pipeline, tag};
            c.next[set] = uint8_t(way ^ 1);
        }
    }
    return pipeline;
}

void lookup_cache(uintptr_t base) {
    if (!on_unless_off("VICIOUS_PIPELINE_LOOKUP_CACHE")) {
        info("pipeline lookup cache: off (VICIOUS_PIPELINE_LOOKUP_CACHE=0)");
        return;
    }
    const std::string why = detour(base + LOOKUP, LOOKUP_ENTRY, sizeof LOOKUP_ENTRY,
                                   reinterpret_cast<uintptr_t>(&lookup), LOOKUP_ORIGINAL);
    if (!why.empty()) {
        warn("pipeline lookup cache: title+" + hex(LOOKUP) + " left as it is: " + why);
        return;
    }
    info("pipeline lookup cache: each recording thread keeps its pipeline lookups (title+" + hex(LOOKUP) +
         ", 128 sets of two; VICIOUS_PIPELINE_LOOKUP_CACHE=0 is off)");
}

// ---- counter loops ----

// `lock add dword ptr [reg], delta` (7 to 9 bytes).
std::vector<uint8_t> lock_add(int reg, int32_t delta) {
    std::vector<uint8_t> out{0xF0};
    if (reg >= 8) out.push_back(0x41);
    out.push_back(0x81);
    const uint8_t low = uint8_t(reg & 7);
    if (low == 4) {
        out.insert(out.end(), {0x04, 0x24});  // [rsp] / [r12]: a SIB byte
    } else if (low == 5) {
        out.insert(out.end(), {0x45, 0x00});  // [rbp] / [r13]: a zero disp8
    } else {
        out.push_back(low);
    }
    uint8_t d[4];
    std::memcpy(d, &delta, 4);
    out.insert(out.end(), d, d + 4);
    return out;
}

// The REX prefix for a reg field `r` and an rm or base field `b` (none when
// neither is past 7).
void rex(std::vector<uint8_t>& out, int r, int b) {
    if (r >= 8 || b >= 8) out.push_back(uint8_t(0x40 | (r >= 8 ? 4 : 0) | (b >= 8 ? 1 : 0)));
}

// A loop's exact equal, for where what it leaves is read after it: every
// register and flag as the loop leaves them, the add made once.
//   mov r_new, delta; lock xadd [at], r_new   (r_new: the old value; [at] added)
//   mov eax, r_new; mov r_cur, r_new          (as the loop's last compare left them)
//   add r_new, delta                          (the value the loop stored)
//   cmp eax, eax                              (ZF 1, CF SF OF AF 0, PF 1: the loop's last compare)
// All 32-bit, so each register's upper half is zero, as after the loop.
std::vector<uint8_t> exact_add(int at, int r_new, int r_cur, int32_t delta) {
    std::vector<uint8_t> out;
    uint8_t d[4];
    std::memcpy(d, &delta, 4);
    rex(out, 0, r_new);
    out.push_back(uint8_t(0xB8 | (r_new & 7)));
    out.insert(out.end(), d, d + 4);
    out.push_back(0xF0);
    rex(out, r_new, at);
    out.insert(out.end(), {0x0F, 0xC1});
    const uint8_t low = uint8_t(at & 7);
    if (low == 4) {
        out.insert(out.end(), {uint8_t(((r_new & 7) << 3) | 4), 0x24});
    } else if (low == 5) {
        out.insert(out.end(), {uint8_t(0x40 | ((r_new & 7) << 3) | 5), 0x00});
    } else {
        out.push_back(uint8_t(((r_new & 7) << 3) | low));
    }
    rex(out, r_new, 0);
    out.insert(out.end(), {0x89, uint8_t(0xC0 | ((r_new & 7) << 3))});
    rex(out, r_new, r_cur);
    out.insert(out.end(), {0x89, uint8_t(0xC0 | ((r_new & 7) << 3) | (r_cur & 7))});
    rex(out, 0, r_new);
    out.insert(out.end(), {0x81, uint8_t(0xC0 | (r_new & 7))});
    out.insert(out.end(), d, d + 4);
    out.insert(out.end(), {0x39, 0xC0});
    return out;
}

// Multi-byte NOPs over `out`.
void nops(uint8_t* out, size_t len) {
    static constexpr uint8_t N[9][9] = {
        {0x90},
        {0x66, 0x90},
        {0x0F, 0x1F, 0x00},
        {0x0F, 0x1F, 0x40, 0x00},
        {0x0F, 0x1F, 0x44, 0x00, 0x00},
        {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00},
        {0x0F, 0x1F, 0x80, 0x00, 0x00, 0x00, 0x00},
        {0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x66, 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
    };
    while (len) {
        const size_t take = std::min<size_t>(len, 9);
        std::memcpy(out, N[take - 1], take);
        out += take;
        len -= take;
    }
}

bool is_reg(const Insn& in, size_t n) { return in.visible(n) && in.op[n].type == ZYDIS_OPERAND_TYPE_REGISTER; }

ZydisRegister full(ZydisRegister r) { return ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LONG_64, r); }

// A memory operand [reg] with no index and no displacement: its base, or NONE.
ZydisRegister plain_base(const Insn& in, size_t n) {
    if (!in.visible(n) || in.op[n].type != ZYDIS_OPERAND_TYPE_MEMORY) return ZYDIS_REGISTER_NONE;
    const auto& m = in.op[n].mem;
    if (m.index != ZYDIS_REGISTER_NONE || m.disp.value != 0) return ZYDIS_REGISTER_NONE;
    return m.base;
}

// Whether `code` decodes as exact_add's six instructions on these registers
// (checked before each is placed).
bool exact_reads_back(const std::vector<uint8_t>& code, int at, int r_new, int r_cur, int32_t delta) {
    const auto reg32 = [](int n) { return ZydisRegister(ZYDIS_REGISTER_EAX + n); };
    const auto reg64 = [](int n) { return ZydisRegister(ZYDIS_REGISTER_RAX + n); };
    size_t off = 0;
    const auto next = [&](ZydisMnemonic m) -> std::optional<Insn> {
        if (off >= code.size()) return std::nullopt;
        Insn in = loader::decode(code.data() + off, code.size() - off, uint64_t(off));
        if (!in.ok() || in.mnemonic() != m) return std::nullopt;
        off += in.len();
        return in;
    };
    const auto mov_imm = next(ZYDIS_MNEMONIC_MOV);
    if (!mov_imm || !is_reg(*mov_imm, 0) || mov_imm->op[0].reg.value != reg32(r_new) ||
        mov_imm->op[1].type != ZYDIS_OPERAND_TYPE_IMMEDIATE || int32_t(mov_imm->op[1].imm.value.s) != delta)
        return false;
    const auto xadd = next(ZYDIS_MNEMONIC_XADD);
    if (!xadd || !(xadd->i.attributes & ZYDIS_ATTRIB_HAS_LOCK) || plain_base(*xadd, 0) != reg64(at) ||
        xadd->op[0].size != 32 || !is_reg(*xadd, 1) || xadd->op[1].reg.value != reg32(r_new))
        return false;
    const auto mov_eax = next(ZYDIS_MNEMONIC_MOV);
    if (!mov_eax || !is_reg(*mov_eax, 0) || !is_reg(*mov_eax, 1) || mov_eax->op[0].reg.value != ZYDIS_REGISTER_EAX ||
        mov_eax->op[1].reg.value != reg32(r_new))
        return false;
    const auto mov_cur = next(ZYDIS_MNEMONIC_MOV);
    if (!mov_cur || !is_reg(*mov_cur, 0) || !is_reg(*mov_cur, 1) || mov_cur->op[0].reg.value != reg32(r_cur) ||
        mov_cur->op[1].reg.value != reg32(r_new))
        return false;
    const auto add = next(ZYDIS_MNEMONIC_ADD);
    if (!add || !is_reg(*add, 0) || add->op[0].reg.value != reg32(r_new) ||
        add->op[1].type != ZYDIS_OPERAND_TYPE_IMMEDIATE || int32_t(add->op[1].imm.value.s) != delta)
        return false;
    const auto cmp = next(ZYDIS_MNEMONIC_CMP);
    if (!cmp || !is_reg(*cmp, 0) || !is_reg(*cmp, 1) || cmp->op[0].reg.value != ZYDIS_REGISTER_EAX ||
        cmp->op[1].reg.value != ZYDIS_REGISTER_EAX)
        return false;
    return off == code.size();
}

void counter_loops(uintptr_t base, const Section& text, const std::vector<Function>& fs) {
    if (!on_unless_off("VICIOUS_COUNTER_LOCK_ADD")) {
        info("counter loops: off (VICIOUS_COUNTER_LOCK_ADD=0)");
        return;
    }
    const uint8_t* code = reinterpret_cast<const uint8_t*>(base + text.rva);
    // Functions with 0x04000000 or 0xfc000000 followed within 16 bytes by a
    // `lock` and `cmpxchg` (0f b1).
    std::vector<Function> candidates;
    for (size_t i = 3; i < text.size; ++i) {
        if ((code[i] != 0x04 && code[i] != 0xFC) || code[i - 1] || code[i - 2] || code[i - 3]) continue;
        const size_t from = i + 1, to = std::min<size_t>(i - 3 + 20, text.size);
        bool lock = false, cmpxchg = false;
        for (size_t j = from; j < to; ++j) {
            lock |= code[j] == 0xF0;
            cmpxchg |= j + 1 < to && code[j] == 0x0F && code[j + 1] == 0xB1;
        }
        if (!lock || !cmpxchg) continue;
        if (const auto f = function_at(fs, uint32_t(text.rva + i - 3))) candidates.push_back(*f);
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Function& a, const Function& b) { return a.begin < b.begin; });
    candidates.erase(std::unique(candidates.begin(), candidates.end(),
                                 [](const Function& a, const Function& b) { return a.begin == b.begin; }),
                     candidates.end());

    struct Change {
        uintptr_t at;
        std::vector<uint8_t> old, now;
    };
    std::vector<Change> changes;
    size_t found = 0, kept_read = 0, exact = 0, too_long = 0;
    std::vector<Insn> ins;
    std::unordered_map<uint64_t, size_t> targets;
    for (const Function& f : candidates) {
        const uint64_t lo = base + f.begin, hi = base + f.end;
        ins.clear();
        targets.clear();
        for (uint64_t ip = lo; ip < hi;) {
            Insn in = loader::decode(reinterpret_cast<const uint8_t*>(ip), size_t(std::min<uint64_t>(15, hi - ip)), ip);
            if (!in.ok()) break;
            const Flow fl = loader::flow(in);
            if (fl == Flow::Branch || fl == Flow::ConditionalBranch) ++targets[in.near_target()];
            ip = in.next();
            ins.push_back(std::move(in));
        }
        if (ins.size() < 7) continue;
        for (size_t k = 2; k + 3 < ins.size(); ++k) {
            const Insn& cx = ins[k];
            if (cx.mnemonic() != ZYDIS_MNEMONIC_CMPXCHG || !(cx.i.attributes & ZYDIS_ATTRIB_HAS_LOCK)) continue;
            const ZydisRegister at = plain_base(cx, 0);
            const int at_n = gpr(at);
            if (at_n < 0 || full(at) != at || cx.op[0].size != 32 || !is_reg(cx, 1)) continue;
            const Insn& lea = ins[k - 2];
            const Insn& mov = ins[k - 1];
            const Insn& cmp = ins[k + 1];
            const Insn& back = ins[k + 2];
            const Insn& jne = ins[k + 3];
            if (lea.mnemonic() != ZYDIS_MNEMONIC_LEA || mov.mnemonic() != ZYDIS_MNEMONIC_MOV ||
                cmp.mnemonic() != ZYDIS_MNEMONIC_CMP || back.mnemonic() != ZYDIS_MNEMONIC_MOV ||
                jne.mnemonic() != ZYDIS_MNEMONIC_JNZ || jne.near_target() != lea.ip)
                continue;
            if (!is_reg(lea, 0) || !lea.memory() || lea.memory()->mem.index != ZYDIS_REGISTER_NONE) continue;
            const int64_t disp = lea.memory()->mem.disp.value;
            if (disp != 0x04000000 && disp != -0x04000000) continue;
            // lea r_new, [r_cur ± 0x4000000]; mov eax, r_cur; lock cmpxchg [at], r_new;
            // cmp r_cur, eax; mov r_cur, eax; jne lea
            const ZydisRegister r_new = lea.op[0].reg.value;
            const ZydisRegister r_cur = full(lea.memory()->mem.base);
            if (ZydisRegisterGetWidth(ZYDIS_MACHINE_MODE_LONG_64, r_new) != 32 || gpr(r_cur) < 0) continue;
            if (!is_reg(mov, 0) || !is_reg(mov, 1) || mov.op[0].reg.value != ZYDIS_REGISTER_EAX ||
                full(mov.op[1].reg.value) != r_cur || cx.op[1].reg.value != r_new || !is_reg(cmp, 0) ||
                !is_reg(cmp, 1) || full(cmp.op[0].reg.value) != r_cur || cmp.op[1].reg.value != ZYDIS_REGISTER_EAX ||
                !is_reg(back, 0) || !is_reg(back, 1) || full(back.op[0].reg.value) != r_cur ||
                back.op[1].reg.value != ZYDIS_REGISTER_EAX)
                continue;
            const uint64_t loop_start = lea.ip, loop_end = jne.next();
            bool entered = false;
            for (const auto& target : targets) entered |= target.first > loop_start && target.first < loop_end;
            if (entered) continue;
            ++found;
            // The load of r_cur just before (an alignment NOP between allowed)
            // goes too, when only the loop's own jump comes to its start.
            uint64_t start = loop_start;
            const size_t pre = (k >= 4 && ins[k - 3].mnemonic() == ZYDIS_MNEMONIC_NOP) ? k - 4 : k - 3;
            if (k >= 3) {
                const Insn& p = ins[pre];
                const auto came = targets.find(loop_start);
                bool between = false;
                for (const auto& target : targets) between |= target.first > p.ip && target.first < loop_start;
                if (p.mnemonic() == ZYDIS_MNEMONIC_MOV && is_reg(p, 0) && full(p.op[0].reg.value) == r_cur &&
                    plain_base(p, 1) == at && (came == targets.end() || came->second <= 1) && !between)
                    start = p.ip;
            }
            // What the loop leaves (r_new, r_cur, eax and the flags): where
            // nothing after it reads them, one lock add; where something may,
            // the loop's exact equal (exact_add), which leaves them as the
            // loop does; where that does not fit, the loop as it is.
            const uint32_t left = (1u << gpr(r_new)) | (1u << gpr(r_cur)) | RAX;
            const int new_n = gpr(full(r_new)), cur_n = gpr(r_cur);
            const size_t span = size_t(loop_end - start);
            std::vector<uint8_t> add;
            if (dead_after(loop_end, lo, hi, left, true)) {
                add = lock_add(at_n, int32_t(disp));
            } else {
                ++kept_read;
                if (new_n < 0 || cur_n < 0 || new_n == 0 || cur_n == 0 || new_n == at_n || cur_n == at_n ||
                    new_n == cur_n) {
                    ++too_long;
                    continue;
                }
                add = exact_add(at_n, new_n, cur_n, int32_t(disp));
                if (add.size() > span || !exact_reads_back(add, at_n, new_n, cur_n, int32_t(disp))) {
                    ++too_long;
                    continue;
                }
                ++exact;
            }
            if (add.size() > span) continue;
            Change c{uintptr_t(start), std::vector<uint8_t>(span), std::vector<uint8_t>(span)};
            std::memcpy(c.old.data(), reinterpret_cast<const void*>(start), span);
            std::memcpy(c.now.data(), add.data(), add.size());
            nops(c.now.data() + add.size(), span - add.size());
            changes.push_back(std::move(c));
        }
    }
    size_t applied = 0;
    for (const Change& c : changes)
        if (patch(c.at, c.old.data(), c.now.data(), c.old.size()).empty()) ++applied;
    info("counter loops: " + std::to_string(applied) + " of " + std::to_string(found) +
         " retry loops on a context's counter add once (" + std::to_string(found - kept_read) +
         " as one lock add, nothing after them reading what they leave; " + std::to_string(exact) +
         " as an exact equal that leaves every register and flag as the loop did; " + std::to_string(too_long) +
         " kept: the exact equal does not fit or its registers overlap; VICIOUS_COUNTER_LOCK_ADD=0 is off)");
}

// ---- divide by four ----

constexpr uint32_t DIVIDE_FORMAT = 0x4d9f28e;  // mov cl, 0x27
constexpr uint8_t DIVIDE_FORMAT_BYTES[] = {0xB1, 0x27};
struct Site {
    uint32_t rva;
    uint8_t len;
    uint8_t old[5];
    uint8_t now[5];
};
constexpr Site DIVIDE_SITES[] = {
    {0x4d9f2c9, 5, {0xE8, 0xF2, 0x00, 0x00, 0x00}, {0x0F, 0x1F, 0x44, 0x00, 0x00}},  // call (the size) -> nop
    {0x4d9f2ce, 2, {0x89, 0xC1}, {0x66, 0x90}},                                      // mov ecx, eax -> nop
    {0x4d9f2df, 3, {0xC1, 0xE9, 0x03}, {0x0F, 0x1F, 0x00}},                          // shr ecx, 3 -> nop
    {0x4d9f2f8, 3, {0x48, 0xF7, 0xF1}, {0xC1, 0xE8, 0x02}},                          // div rcx -> shr eax, 2
};
// Where the remainder is read after: the divisor set where the call was,
// the divide kept.
constexpr Site DIVIDE_EXACT[] = {
    {0x4d9f2c9, 5, {0xE8, 0xF2, 0x00, 0x00, 0x00}, {0xB9, 0x04, 0x00, 0x00, 0x00}},  // call (the size) -> mov ecx, 4
    {0x4d9f2ce, 2, {0x89, 0xC1}, {0x66, 0x90}},                                      // mov ecx, eax -> nop
    {0x4d9f2df, 3, {0xC1, 0xE9, 0x03}, {0x0F, 0x1F, 0x00}},                          // shr ecx, 3 -> nop
};

// Whether the instruction reads or writes `reg` (by number) in any width,
// memory operands included.
bool touches(const Insn& in, int reg, bool writes_only) {
    for (size_t k = 0; k < in.i.operand_count; ++k) {
        const ZydisDecodedOperand& o = in.op[k];
        if (o.type == ZYDIS_OPERAND_TYPE_REGISTER && gpr(o.reg.value) == reg) {
            if (!writes_only || (o.actions & ZYDIS_OPERAND_ACTION_MASK_WRITE)) return true;
        } else if (!writes_only && o.type == ZYDIS_OPERAND_TYPE_MEMORY &&
                   (gpr(o.mem.base) == reg || gpr(o.mem.index) == reg)) {
            return true;
        }
    }
    return false;
}

// Places `sites` together, or none of them.
std::string place_all(uintptr_t base, const Site* sites, size_t n) {
    for (size_t k = 0; k < n; ++k) {
        const std::string why = patch(base + sites[k].rva, sites[k].old, sites[k].now, sites[k].len);
        if (!why.empty()) {
            for (size_t b = 0; b < k; ++b) patch(base + sites[b].rva, sites[b].now, sites[b].old, sites[b].len);
            return "title+" + hex(sites[k].rva) + ": " + why;
        }
    }
    return {};
}

void divide_shift(uintptr_t base, const std::vector<Function>& fs) {
    if (!on_unless_off("VICIOUS_DIVIDE_SHIFT")) {
        info("divide by four: off (VICIOUS_DIVIDE_SHIFT=0)");
        return;
    }
    const auto left = [](const std::string& why) { warn("divide by four: left as it is (" + why + ")"); };
    if (std::memcmp(reinterpret_cast<const void*>(base + DIVIDE_FORMAT), DIVIDE_FORMAT_BYTES, 2) != 0)
        return left("title+" + hex(DIVIDE_FORMAT) + " is not mov cl, 0x27");
    for (const Site& s : DIVIDE_SITES)
        if (std::memcmp(reinterpret_cast<const void*>(base + s.rva), s.old, s.len) != 0)
            return left("title+" + hex(s.rva) + " holds other code");
    const std::optional<Function> f = function_at(fs, DIVIDE_SITES[3].rva);
    if (!f || !function_at(fs, DIVIDE_FORMAT) || function_at(fs, DIVIDE_FORMAT)->begin != f->begin)
        return left("no one function holds title+" + hex(DIVIDE_FORMAT) + " to title+" + hex(DIVIDE_SITES[3].rva));
    const uint64_t lo = base + f->begin, hi = base + f->end;
    // The function decoded from its start, and where its branches land.
    std::vector<Insn> ins;
    std::unordered_map<uint64_t, size_t> targets;
    for (uint64_t ip = lo; ip < hi;) {
        Insn in = loader::decode(reinterpret_cast<const uint8_t*>(ip), size_t(std::min<uint64_t>(15, hi - ip)), ip);
        if (!in.ok()) break;
        const Flow fl = loader::flow(in);
        if (fl == Flow::Branch || fl == Flow::ConditionalBranch) ++targets[in.near_target()];
        ip = in.next();
        ins.push_back(std::move(in));
    }
    const auto index_of = [&](uint32_t rva) -> int64_t {
        const auto it = std::lower_bound(ins.begin(), ins.end(), base + rva,
                                         [](const Insn& in, uint64_t v) { return in.ip < v; });
        return it != ins.end() && it->ip == base + rva ? int64_t(it - ins.begin()) : -1;
    };
    const int64_t at_format = index_of(DIVIDE_FORMAT), at_call = index_of(DIVIDE_SITES[0].rva),
                  at_mov = index_of(DIVIDE_SITES[1].rva), at_shr = index_of(DIVIDE_SITES[2].rva),
                  at_div = index_of(DIVIDE_SITES[3].rva);
    if (at_format < 0 || at_call < 0 || at_mov != at_call + 1 || at_shr < 0 || at_div < 0)
        return left("the sites are not instructions of the function as it decodes");
    // A branch landing in (from, to]: another path that brings other values.
    const auto entered = [&](uint64_t from, uint64_t to) {
        for (const auto& [t, n] : targets)
            if (t > from && t <= to) return true;
        return false;
    };
    // The call's format is 0x27 (32 bits a texel, so the divisor is 4) on
    // every path into it: nothing between changes RCX, nothing lands between.
    for (int64_t k = at_format + 1; k < at_call; ++k) {
        const Flow fl = loader::flow(ins[size_t(k)]);
        if (fl == Flow::Call || fl == Flow::IndirectCall || touches(ins[size_t(k)], 1, true))
            return left("RCX may change between the format and the call, at title+" +
                        hex(uint32_t(ins[size_t(k)].ip - base)));
    }
    if (entered(base + DIVIDE_FORMAT, base + DIVIDE_SITES[0].rva))
        return left("a branch lands between the format and the call");
    // Without the call, EAX is not the size: it must be written again before
    // anything reads it.
    const uint64_t after_mov = base + DIVIDE_SITES[1].rva + DIVIDE_SITES[1].len;
    const uint64_t after_shr = base + DIVIDE_SITES[2].rva + DIVIDE_SITES[2].len;
    const uint64_t after_div = base + DIVIDE_SITES[3].rva + DIVIDE_SITES[3].len;
    uint64_t eax_read = 0;
    if (!dead_after(after_mov, lo, hi, RAX, false, {}, 4096, &eax_read))
        return left("EAX is read after the call" +
                    (eax_read ? " at title+" + hex(uint32_t(eax_read - base)) : std::string()));
    // The shift's flags, gone with it, are not read.
    if (!dead_after(after_shr, lo, hi, 0, true)) return left("the flags of shr ecx, 3 are read after it");
    // From the call to the shift one straight run: no branch in it, none
    // landing in it, and nothing between the move and the shift touches RCX
    // (it held the size there; now it holds 4 from the call's room on).
    if (entered(base + DIVIDE_SITES[0].rva, base + DIVIDE_SITES[2].rva))
        return left("a branch lands between the call and the shift");
    for (int64_t k = at_mov + 1; k < at_shr; ++k)
        if (loader::flow(ins[size_t(k)]) != Flow::Next || touches(ins[size_t(k)], 1, false))
            return left("title+" + hex(uint32_t(ins[size_t(k)].ip - base)) +
                        " between the move and the shift branches or uses RCX");

    // The shift in place of the divide is exact only when RDX is 0 and RAX
    // fits 32 bits at the divide, and nothing reads RCX (no longer 4) or EDX
    // (no longer the remainder) after.
    std::string why_not_shift;
    uint64_t edx_read = 0;
    const bool rcx_dead =
        dead_after(after_mov, lo, hi, RCX, false, {base + DIVIDE_SITES[2].rva, base + DIVIDE_SITES[3].rva});
    const bool rdx_dead = dead_after(after_div, lo, hi, RDX, false, {}, 4096, &edx_read);
    if (!rdx_dead) {
        why_not_shift = "EDX, the remainder, is read after it" +
                        (edx_read ? " at title+" + hex(uint32_t(edx_read - base)) : std::string());
    } else if (!rcx_dead) {
        why_not_shift = "RCX, the divisor, is read after it";
    } else if (entered(base + DIVIDE_SITES[2].rva, base + DIVIDE_SITES[3].rva)) {
        why_not_shift = "a branch lands between the shift and the divide";
    } else {
        // The last writes of RAX and RDX before the divide, in the straight
        // run from the call.
        int64_t rax_at = -1, rdx_at = -1;
        bool straight = true;
        for (int64_t k = at_mov + 1; k < at_div; ++k) {
            const Insn& in = ins[size_t(k)];
            if (loader::flow(in) != Flow::Next) straight = false;
            if (touches(in, 0, true)) rax_at = k;
            if (touches(in, 2, true)) rdx_at = k;
        }
        const auto zeroes_edx = [](const Insn& in) {
            return (in.mnemonic() == ZYDIS_MNEMONIC_XOR || in.mnemonic() == ZYDIS_MNEMONIC_SUB) &&
                   in.i.operand_count_visible == 2 && in.reg(0) == in.reg(1) &&
                   (in.reg(0) == ZYDIS_REGISTER_EDX || in.reg(0) == ZYDIS_REGISTER_RDX);
        };
        const auto writes_eax = [](const Insn& in) {
            return in.reg(0) == ZYDIS_REGISTER_EAX && in.visible(0) &&
                   (in.op[0].actions & ZYDIS_OPERAND_ACTION_WRITE) && !(in.op[0].actions & ZYDIS_OPERAND_ACTION_CONDWRITE);
        };
        if (!straight)
            why_not_shift = "the run from the call to the divide branches";
        else if (rdx_at < 0 || !zeroes_edx(ins[size_t(rdx_at)]))
            why_not_shift = "RDX is not cleared right before it";
        else if (rax_at < 0 || !writes_eax(ins[size_t(rax_at)]))
            why_not_shift = "RAX is not a 32-bit value there";
    }
    if (why_not_shift.empty()) {
        if (const std::string why = place_all(base, DIVIDE_SITES, std::size(DIVIDE_SITES)); !why.empty())
            return left(why);
        info("divide by four: title+" + hex(DIVIDE_SITES[3].rva) +
             " divides by shifting, the size call before it gone (VICIOUS_DIVIDE_SHIFT=0 is off)");
        return;
    }
    if (const std::string why = place_all(base, DIVIDE_EXACT, std::size(DIVIDE_EXACT)); !why.empty())
        return left(why);
    info("divide by four: the size call before title+" + hex(DIVIDE_SITES[3].rva) +
         " gone, the divisor set in its place; the divide stays (" + why_not_shift +
         ") (VICIOUS_DIVIDE_SHIFT=0 is off)");
}

// ---- slot scan ----

constexpr uint32_t SCAN = 0x4da9ec0;
// push rsi; push rdi; sub rsp, 0x28
constexpr uint8_t SCAN_ENTRY[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28};
constexpr uint32_t SCAN_SETUP = 0x4e8aa10;
constexpr uint32_t SCAN_EACH = 0x4da9f50;
// The slots: [context + 0xdb40, context + 0x12180), 2,248 of 8 bytes.
constexpr size_t SLOTS_FROM = 0xdb40, SLOTS_TO = 0x12180;
static_assert(SLOTS_TO - SLOTS_FROM == 140 * 128 + 64);

std::atomic<uintptr_t> SCAN_ORIGINAL{0};

using Each = void (*)(uint8_t*, uintptr_t);

// Each slot that holds something, in order: handed to `each`, then cleared.
void slots_of(uint8_t* context, Each each, uint64_t* p, size_t count) {
    for (size_t k = 0; k < count; ++k) {
        const uint64_t v = p[k];
        if (v != 0) {
            each(context, uintptr_t(v));
            p[k] = 0;
        }
    }
}

void scan_slots(uint8_t* context, Each each) {
    uint64_t* p = reinterpret_cast<uint64_t*>(context + SLOTS_FROM);
    uint64_t* const end = reinterpret_cast<uint64_t*>(context + SLOTS_FROM + 140 * 128);
    for (; p < end; p += 16) {
        const __m256i a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
        const __m256i b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 4));
        const __m256i c = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 8));
        const __m256i d = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 12));
        const __m256i any = _mm256_or_si256(_mm256_or_si256(a, b), _mm256_or_si256(c, d));
        if (!_mm256_testz_si256(any, any)) slots_of(context, each, p, 16);
    }
    // The last 64 bytes.
    const __m256i a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
    const __m256i b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 4));
    const __m256i any = _mm256_or_si256(a, b);
    if (!_mm256_testz_si256(any, any)) slots_of(context, each, p, 8);
}

// In place of the title's pass: its setup, then the slots.
void scan(uint8_t* context) {
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    reinterpret_cast<void (*)(uint8_t*)>(base + SCAN_SETUP)(context);
    scan_slots(context, reinterpret_cast<Each>(base + SCAN_EACH));
}

void slot_scan(uintptr_t base) {
    if (!on_unless_off("VICIOUS_SLOT_SCAN")) {
        info("slot scan: off (VICIOUS_SLOT_SCAN=0)");
        return;
    }
    vicious_simd_cpu_t cpu{};
    vicious_simd_cpu(&cpu);
    if (!cpu.avx2) {
        info("slot scan: left as it is (no AVX2)");
        return;
    }
    const std::string why =
        detour(base + SCAN, SCAN_ENTRY, sizeof SCAN_ENTRY, reinterpret_cast<uintptr_t>(&scan), SCAN_ORIGINAL);
    if (!why.empty()) {
        warn("slot scan: title+" + hex(SCAN) + " left as it is: " + why);
        return;
    }
    info("slot scan: the render thread's pass over the context's slots tests 16 at a time (title+" + hex(SCAN) +
         "; VICIOUS_SLOT_SCAN=0 is off)");
}

// ---- tangent ----

constexpr uint32_t TAN_SLOT = 0x6794710;  // the tanf import's slot
constexpr uint32_t TAN_THUNK = 0x5f40840;  // jmp [rip+0x853eca], through that slot
constexpr uint8_t TAN_THUNK_BYTES[] = {0xFF, 0x25, 0xCA, 0x3E, 0x85, 0x00};

std::atomic<uintptr_t> TAN_ORIGINAL{0};

// tan(x) for |x| up to 1e5: x reduced by pi/2 in two parts, then a [7/6]
// Pade approximant on [-pi/4, pi/4] (relative error under 2e-12).
float tan_core(float x) {
    constexpr double INV_HALF_PI = 0.6366197723675814;
    constexpr double HALF_PI_HI = 1.5707963267341256;
    constexpr double HALF_PI_LO = 6.077100506506192e-11;
    const double xd = x;
    const double kf = std::round(xd * INV_HALF_PI);
    const int64_t k = int64_t(kf);
    const double r = (xd - kf * HALF_PI_HI) - kf * HALF_PI_LO;
    const double r2 = r * r;
    const double num = r * (135135.0 + r2 * (-17325.0 + r2 * (378.0 - r2)));
    const double den = 135135.0 + r2 * (-62370.0 + r2 * (3150.0 - 28.0 * r2));
    return (k & 1) == 0 ? float(num / den) : float(-den / num);
}

float tan_hook(float x) {
    if (std::isfinite(x) && std::fabs(x) <= 1.0e5f) return tan_core(x);
    return reinterpret_cast<float (*)(float)>(TAN_ORIGINAL.load(std::memory_order_acquire))(x);
}

void fast_tan(uintptr_t base) {
    if (!on_when_asked("VICIOUS_FAST_TAN")) return;
    if (std::memcmp(reinterpret_cast<const void*>(base + TAN_THUNK), TAN_THUNK_BYTES, sizeof TAN_THUNK_BYTES) != 0) {
        warn("fast tangent: left as it is (title+" + hex(TAN_THUNK) + " is not the tanf thunk)");
        return;
    }
    const uintptr_t old = read<uintptr_t>(base + TAN_SLOT);
    if (!old) {
        warn("fast tangent: left as it is (the tanf slot is empty)");
        return;
    }
    TAN_ORIGINAL.store(old, std::memory_order_release);
    const uintptr_t now = reinterpret_cast<uintptr_t>(&tan_hook);
    uint8_t old_bytes[8], now_bytes[8];
    std::memcpy(old_bytes, &old, 8);
    std::memcpy(now_bytes, &now, 8);
    const std::string why = patch(base + TAN_SLOT, old_bytes, now_bytes, 8);
    if (!why.empty()) {
        warn("fast tangent: left as it is: " + why);
        return;
    }
    info("fast tangent: the title's tanf is a rational approximation within half a unit in the last place "
         "(VICIOUS_FAST_TAN=1)");
}

}  // namespace

void install(std::string_view blake3_hex, uintptr_t base, const std::vector<Section>& sections) {
    if (!image::same_name(blake3_hex, BUILD)) {
        info("title CPU work: not this build's addresses; nothing changed");
        return;
    }
    BASE.store(base, std::memory_order_release);
    const Section* text = nullptr;
    const Section* pdata = nullptr;
    for (const Section& s : sections) {
        if (image::same_name(s.name, ".text")) text = &s;
        if (image::same_name(s.name, ".pdata")) pdata = &s;
    }
    std::vector<Function> fs;
    if (text && pdata) fs = functions(base, *text, *pdata);
    lookup_cache(base);
    if (text && !fs.empty()) {
        counter_loops(base, *text, fs);
        divide_shift(base, fs);
    } else {
        warn("title CPU work: no .text or .pdata; counter loops and divide by four left as they are");
    }
    slot_scan(base);
    fast_tan(base);
}

void frame() { FRAMES.fetch_add(1, std::memory_order_relaxed); }

}  // namespace vicious::app::titlecpu
