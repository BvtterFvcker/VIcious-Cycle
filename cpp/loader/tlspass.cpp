// Fewer of the title's TLS loads made thunk calls (tlspass.h).
//
// tls.cpp turns every `mov r64, gs:[0x58]` (the thread's TLS array) into a
// call to a thunk that yields &array[index], and sets the image's
// `_tls_index` to 0: 53,246 calls in the title, many in hot code. Two passes
// come before it, each over whole functions as .pdata bounds them, decoded
// (never a byte guess), with registers followed along every path. Each
// leaves the title's code doing exactly what it did; where that is not
// proven, the code stays as it was.
//
// - Loads after a check: before a thread-local with a dynamic initializer
//   is used, the compiler checks `cmp byte [block + 8], 0` and calls the
//   on-demand initializer (`__dyn_tls_on_demand_init`, found by its bytes)
//   when it is 0. The check stays: a thread that started before the title's
//   images were attached got no thread notice, and the check is what
//   initializes it. The check's offset is encoded in 32 bits; in 8 it is
//   three bytes shorter, and that room takes the next `mov r, gs:[0x58];
//   mov r, [r]` inline as `mov r, gs:[0x58]; mov r, [r + index*8]` (13
//   bytes for 12). Placed where no branch lands inside what moves and the
//   initializer call comes back to the inline load on every path.
// - Keep the index: every read of `_tls_index` (all found: each 32-bit
//   displacement in the code that would reach it is decoded in its
//   function) must reach only `[array + index*8]` reads, with the index
//   from that read and the array from a `gs:[0x58]` load (or a copy of one)
//   on every path into them. Then `_tls_index` keeps the system's index:
//   a load that reaches only such reads stays a plain load; one that
//   reaches anything else stays a thunk call, and the reads it reaches
//   become `[array]` (every load reaching such a read is then a thunk call
//   too). A value that leaves what the decoder can follow counts as
//   anything else. One read of the index not proven, anywhere: none of
//   this pass, the index 0 and every load a thunk call, as before.
#include "loader/tlspass.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unordered_map>

#include "loader/decode.h"

namespace vicious::loader::tlspass {

namespace {

// `mov r64, gs:[0x58]` is `65 REX 8B ModRM 25 58 00 00 00`.
constexpr size_t kLoadLen = 9;
// `xor r8d, r8d; xor ecx, ecx; lea edx, [r8 + 2]; jmp`: the compiler's
// on-demand initializer of a thread's dynamic thread-locals.
constexpr uint8_t kInitBytes[10] = {0x45, 0x33, 0xC0, 0x33, 0xC9, 0x41, 0x8D, 0x50, 0x02, 0xE9};
// The registers a call may change, and those it may read as arguments.
constexpr uint16_t kVolatile = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 8) | (1u << 9) | (1u << 10) | (1u << 11);
constexpr uint16_t kArguments = (1u << 1) | (1u << 2) | (1u << 8) | (1u << 9);
// Instructions one path may follow from one load before the pass gives up.
constexpr size_t kWalkBudget = size_t(1) << 18;

std::string hex(uint64_t v) {
    char out[24];
    std::snprintf(out, sizeof out, "0x%llx", static_cast<unsigned long long>(v));
    return out;
}

int gpr(ZydisRegister r) {
    if (r == ZYDIS_REGISTER_NONE) return -1;
    return gpr_number(ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LONG_64, r));
}

uint16_t bit(int r) { return uint16_t(1u << r); }

// What the passes ask of one decoded instruction.
struct Step {
    uint64_t ip = 0;
    uint64_t target = 0;  // a relative branch's or call's
    uint32_t len = 0;
    Flow flow = Flow::Next;
    ZydisMnemonic mnemonic = ZYDIS_MNEMONIC_INVALID;
    uint16_t reads = 0;    // general registers read (memory bases and indexes too)
    uint16_t writes = 0;   // written whole (32 or 64 bits)
    uint16_t changes = 0;  // written in any way
    // The explicit memory operand: which operand (-1 none), its base and
    // index (general registers, else -1), scale, displacement.
    int8_t mem_at = -1, base = -1, index = -1;
    bool indexed = false, rip = false, segment = false;
    uint8_t scale = 0, disp_size = 0;
    int64_t disp = 0;
    uint64_t rip_to = 0;  // where a RIP-relative operand points
    // Explicit operands 0 and 1 when general registers (else -1), sizes.
    int8_t reg0 = -1, reg1 = -1;
    uint16_t size0 = 0, size1 = 0;
    uint8_t visible = 0;
    bool imm1 = false;  // operand 1 is an immediate
    uint64_t imm = 0;
};

Step step_of(const Insn& in) {
    Step s;
    s.ip = in.ip;
    s.len = uint32_t(in.len());
    s.flow = flow(in);
    s.target = in.near_target();
    s.mnemonic = in.mnemonic();
    s.visible = in.i.operand_count_visible;
    for (size_t k = 0; k < in.i.operand_count; ++k) {
        const ZydisDecodedOperand& o = in.op[k];
        if (o.type == ZYDIS_OPERAND_TYPE_REGISTER) {
            const int n = gpr(o.reg.value);
            if (n < 0) continue;
            if (o.actions & ZYDIS_OPERAND_ACTION_MASK_READ) s.reads |= bit(n);
            if (o.actions & ZYDIS_OPERAND_ACTION_MASK_WRITE) {
                s.changes |= bit(n);
                // A 32-bit write clears the upper half; 8 and 16 bits keep it.
                if ((o.actions & ZYDIS_OPERAND_ACTION_WRITE) &&
                    ZydisRegisterGetWidth(ZYDIS_MACHINE_MODE_LONG_64, o.reg.value) >= 32)
                    s.writes |= bit(n);
            }
        } else if (o.type == ZYDIS_OPERAND_TYPE_MEMORY) {
            const int b = gpr(o.mem.base), x = gpr(o.mem.index);
            if (b >= 0) s.reads |= bit(b);
            if (x >= 0) s.reads |= bit(x);
            if (k < s.visible && s.mem_at < 0) {
                s.mem_at = int8_t(k);
                s.base = int8_t(b);
                s.index = int8_t(x);
                s.indexed = o.mem.index != ZYDIS_REGISTER_NONE;
                s.rip = o.mem.base == ZYDIS_REGISTER_RIP;
                s.segment = o.mem.segment == ZYDIS_REGISTER_FS || o.mem.segment == ZYDIS_REGISTER_GS;
                s.scale = o.mem.scale;
                s.disp = o.mem.disp.value;
                s.disp_size = uint8_t(in.i.raw.disp.size / 8);
                if (s.rip) s.rip_to = in.ip + in.len() + uint64_t(o.mem.disp.value);
            }
        }
    }
    if (s.visible >= 1 && in.op[0].type == ZYDIS_OPERAND_TYPE_REGISTER) {
        s.reg0 = int8_t(gpr(in.op[0].reg.value));
        s.size0 = in.op[0].size;
    } else if (s.visible >= 1) {
        s.size0 = in.op[0].size;
    }
    if (s.visible >= 2 && in.op[1].type == ZYDIS_OPERAND_TYPE_REGISTER) {
        s.reg1 = int8_t(gpr(in.op[1].reg.value));
        s.size1 = in.op[1].size;
    }
    if (s.visible >= 2 && in.op[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
        s.imm1 = true;
        s.imm = in.op[1].imm.value.u;
    }
    return s;
}

// One run of instructions decoded from its start: in order, by address.
struct Unit {
    std::vector<Step> steps;
    // The step at `ip`, or -1.
    int64_t at(uint64_t ip) const {
        const auto it = std::lower_bound(steps.begin(), steps.end(), ip,
                                         [](const Step& s, uint64_t v) { return s.ip < v; });
        return it != steps.end() && it->ip == ip ? int64_t(it - steps.begin()) : -1;
    }
    bool indirect = false;  // an indirect jump in it
    std::unordered_map<uint64_t, uint32_t> targets;  // where its relative branches land, how many
};

// Decodes [from, to) of the section (offsets), addresses as image offsets.
// A run outside every function ends at padding (`stop_at_int3`). False on an
// instruction that does not decode before `to` (the steps up to it kept).
bool decode_unit(const uint8_t* code, size_t from, size_t to, uint32_t rva, bool stop_at_int3, Unit& u) {
    u.steps.clear();
    u.targets.clear();
    u.indirect = false;
    size_t at = from;
    bool whole = true;
    while (at < to) {
        const Insn in = decode(code + at, to - at, uint64_t(rva) + at);
        if (!in.ok()) {
            whole = false;
            break;
        }
        if (stop_at_int3 && in.mnemonic() == ZYDIS_MNEMONIC_INT3) break;
        u.steps.push_back(step_of(in));
        at += in.len();
    }
    for (const Step& s : u.steps) {
        if (s.flow == Flow::Branch || s.flow == Flow::ConditionalBranch) u.targets[s.target]++;
        if (s.flow == Flow::IndirectBranch) u.indirect = true;
    }
    return whole;
}

// `mov r64, gs:[0x58]` at `pos`: its register (never RSP), else -1.
int gs_load(const uint8_t* code, size_t len, size_t pos) {
    if (pos + kLoadLen > len) return -1;
    const uint8_t* c = code + pos;
    const uint8_t rex = c[1];
    const int reg = int((c[3] >> 3) & 7) | ((rex & 4) ? 8 : 0);
    if (c[0] == 0x65 && (rex == 0x48 || rex == 0x4C) && c[2] == 0x8B && (c[3] & 0xC7) == 0x04 && c[4] == 0x25 &&
        c[5] == 0x58 && c[6] == 0 && c[7] == 0 && c[8] == 0 && reg != 4)
        return reg;
    return -1;
}

int gs_load(const uint8_t* code, size_t len, uint32_t rva, const Step& s) {
    return s.len == kLoadLen ? gs_load(code, len, size_t(s.ip - rva)) : -1;
}

// `mov reg, [reg]` (3 bytes; not RSP, RBP, R12, R13).
bool self_deref(const uint8_t* code, size_t pos, const Step& s, int reg) {
    if (s.len != 3 || (reg & 7) == 4 || (reg & 7) == 5) return false;
    const uint8_t hi = uint8_t((reg >> 3) & 1), lo = uint8_t(reg & 7);
    return code[pos] == uint8_t(0x48 | (hi << 2) | hi) && code[pos + 1] == 0x8B && code[pos + 2] == uint8_t((lo << 3) | lo);
}

// `mov dst, src`, both general registers of `width` bits: true with them.
bool copy_of(const Step& s, uint16_t width, int& dst, int& src) {
    if (s.mnemonic != ZYDIS_MNEMONIC_MOV || s.visible != 2 || s.reg0 < 0 || s.reg1 < 0 || s.size0 != width ||
        s.size1 != width)
        return false;
    dst = s.reg0;
    src = s.reg1;
    return true;
}

// `mov r32, [rip + _tls_index]`: the register, else -1.
int index_read(const Step& s, uint32_t index_rva) {
    if (s.mnemonic != ZYDIS_MNEMONIC_MOV || s.visible != 2 || s.reg0 < 0 || s.size0 != 32 || s.mem_at != 1 || !s.rip ||
        s.segment || s.rip_to != index_rva)
        return -1;
    return s.reg0;
}

// `mov dst64, [base + index*8]` (no displacement, no segment, index not the base).
bool scaled(const Step& s) {
    return s.mnemonic == ZYDIS_MNEMONIC_MOV && s.visible == 2 && s.reg0 >= 0 && s.size0 == 64 && s.mem_at == 1 &&
           s.base >= 0 && !s.rip && !s.segment && s.indexed && s.index >= 0 && s.scale == 8 && s.disp == 0 &&
           s.index != s.base;
}

// Reads `reg` only as `[reg]` (no index, no displacement, no segment).
bool zero_deref(const Step& s, int reg) {
    if (s.mem_at != 0 && s.mem_at != 1) return false;
    if (s.base != reg || s.indexed || s.disp != 0 || s.segment) return false;
    const int other = 1 - s.mem_at;
    if (other < s.visible) {
        const int r = other == 0 ? s.reg0 : s.reg1;
        // `mov reg, [reg]` writes it; anything else that names it reads it.
        if (r == reg) return s.mnemonic == ZYDIS_MNEMONIC_MOV && other == 0;
    }
    return true;
}

void fill_nops(uint8_t* at, size_t n) {
    static constexpr uint8_t nops[9][9] = {{0x90},
                                           {0x66, 0x90},
                                           {0x0F, 0x1F, 0x00},
                                           {0x0F, 0x1F, 0x40, 0x00},
                                           {0x0F, 0x1F, 0x44, 0x00, 0x00},
                                           {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00},
                                           {0x0F, 0x1F, 0x80, 0x00, 0x00, 0x00, 0x00},
                                           {0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
                                           {0x66, 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00}};
    while (n > 0) {
        const size_t take = std::min<size_t>(n, 9);
        std::memcpy(at, nops[take - 1], take);
        at += take;
        n -= take;
    }
}

// `mov reg, gs:[0x58]; mov reg, [reg + index*8]` at `out`; its length.
size_t put_inline(uint8_t* out, int reg, uint32_t index) {
    const uint8_t hi = uint8_t((reg >> 3) & 1), lo = uint8_t(reg & 7);
    const uint8_t load[9] = {0x65, uint8_t(0x48 | (hi << 2)), 0x8B, uint8_t((lo << 3) | 4), 0x25, 0x58, 0, 0, 0};
    std::memcpy(out, load, 9);
    const uint32_t disp = index * 8;
    size_t n = 9;
    out[n++] = uint8_t(0x48 | (hi << 2) | hi);
    out[n++] = 0x8B;
    // [r12 + disp] needs a SIB byte; the guard loads never use RSP.
    const bool sib = lo == 4;
    if (disp <= 127) {
        out[n++] = uint8_t(0x40 | (lo << 3) | lo);
        if (sib) out[n++] = 0x24;
        out[n++] = uint8_t(disp);
    } else {
        out[n++] = uint8_t(0x80 | (lo << 3) | lo);
        if (sib) out[n++] = 0x24;
        std::memcpy(out + n, &disp, 4);
        n += 4;
    }
    return n;
}

// `cmp byte [base + disp8], imm8` at `out`; its length.
size_t put_compare(uint8_t* out, int base, int8_t disp, uint8_t imm) {
    size_t n = 0;
    if (base >= 8) out[n++] = 0x41;
    out[n++] = 0x80;
    out[n++] = uint8_t(0x40 | (7 << 3) | (base & 7));
    if ((base & 7) == 4) out[n++] = 0x24;
    out[n++] = uint8_t(disp);
    out[n++] = imm;
    return n;
}

// A relative jump or call written at `out` (image offset `at`) to `to`.
size_t put_rel32(uint8_t* out, const uint8_t* opcode, size_t opcode_len, uint64_t at, uint64_t to) {
    std::memcpy(out, opcode, opcode_len);
    const int32_t rel = int32_t(int64_t(to) - int64_t(at + opcode_len + 4));
    std::memcpy(out + opcode_len, &rel, 4);
    return opcode_len + 4;
}

bool fits8(int64_t v) { return v >= -128 && v <= 127; }

// No relative branch lands in (from, to) but at `allowed`, and there only `count` of them.
bool none_land(const Unit& u, uint64_t from, uint64_t to, uint64_t allowed, uint32_t count) {
    for (const auto& [t, n] : u.targets) {
        if (t <= from || t >= to) continue;
        if (t == allowed && n == count) continue;
        return false;
    }
    return true;
}

// The registers held from a `gs:[0x58]` load (`array`) and from a read of
// `_tls_index` (`index`) on every path into a step.
struct Held {
    uint16_t array = 0, index = 0;
};

// What every path into each step of `u` brings (from the run's start,
// where nothing is held; a step only an indirect jump reaches holds
// nothing; with an indirect jump in the run, every step also meets what the
// jumps leave).
std::vector<Held> held_on_every_path(const Unit& u, const uint8_t* code, size_t len, uint32_t rva, uint32_t index_rva) {
    const size_t n = u.steps.size();
    std::vector<Held> in(n);
    std::vector<uint8_t> reached(n, 0);
    const auto out_of = [&](size_t k) {
        const Step& s = u.steps[k];
        Held h = in[k];
        int dst = -1, src = -1;
        if (const int g = gs_load(code, len, rva, s); g >= 0) {
            h.array |= bit(g);
            h.index &= uint16_t(~bit(g));
        } else if (const int r = index_read(s, index_rva); r >= 0) {
            h.index |= bit(r);
            h.array &= uint16_t(~bit(r));
        } else if (copy_of(s, 64, dst, src)) {
            const bool a = (h.array >> src) & 1, x = (h.index >> src) & 1;
            h.array = uint16_t((h.array & ~bit(dst)) | (a ? bit(dst) : 0));
            h.index = uint16_t((h.index & ~bit(dst)) | (x ? bit(dst) : 0));
        } else if (copy_of(s, 32, dst, src)) {
            const bool x = (h.index >> src) & 1;
            h.array &= uint16_t(~bit(dst));
            h.index = uint16_t((h.index & ~bit(dst)) | (x ? bit(dst) : 0));
        } else {
            h.array &= uint16_t(~s.changes);
            h.index &= uint16_t(~s.changes);
        }
        if (s.flow == Flow::Call || s.flow == Flow::IndirectCall) {
            h.array &= uint16_t(~kVolatile);
            h.index &= uint16_t(~kVolatile);
        }
        return h;
    };
    std::vector<std::pair<size_t, Held>> work;
    const auto meet = [&](size_t k, Held h) {
        if (k >= n) return;
        if (!reached[k]) {
            reached[k] = 1;
            in[k] = h;
            work.emplace_back(k, h);
            return;
        }
        const Held m{uint16_t(in[k].array & h.array), uint16_t(in[k].index & h.index)};
        if (m.array != in[k].array || m.index != in[k].index) {
            in[k] = m;
            work.emplace_back(k, m);
        }
    };
    const auto run = [&]() {
        while (!work.empty()) {
            const size_t k = work.back().first;
            work.pop_back();
            const Step& s = u.steps[k];
            const Held h = out_of(k);
            switch (s.flow) {
                case Flow::Next:
                case Flow::Call:
                case Flow::IndirectCall:
                    meet(k + 1, h);
                    break;
                case Flow::Branch:
                    if (const int64_t t = u.at(s.target); t >= 0) meet(size_t(t), h);
                    break;
                case Flow::ConditionalBranch:
                    if (const int64_t t = u.at(s.target); t >= 0) meet(size_t(t), h);
                    meet(k + 1, h);
                    break;
                default:
                    break;
            }
        }
    };
    meet(0, Held{});
    run();
    for (size_t k = 0; k < n; ++k)
        if (!reached[k]) {
            meet(k, Held{});
            run();
        }
    if (u.indirect) {
        for (bool changed = true; changed;) {
            changed = false;
            Held left{0xFFFF, 0xFFFF};
            for (size_t k = 0; k < n; ++k)
                if (u.steps[k].flow == Flow::IndirectBranch) {
                    const Held h = out_of(k);
                    left.array &= h.array;
                    left.index &= h.index;
                }
            for (size_t k = 0; k < n; ++k) {
                const Held m{uint16_t(in[k].array & left.array), uint16_t(in[k].index & left.index)};
                if (m.array != in[k].array || m.index != in[k].index) {
                    in[k] = m;
                    work.emplace_back(k, m);
                    changed = true;
                }
            }
            run();
        }
    }
    return in;
}

// Follows a value from step `from` on, in the registers of `held` and the
// ones it is copied to (`copies`: bit 0 64-bit moves, bit 1 32-bit ones),
// along every path. `use(step, read)` is told of each step that reads it
// (`read`: which of the registers); `leaves(step, within)` of each place it
// goes where the walk cannot follow (an argument of a call whose callee may
// read it, a return in RAX, a jump out of the run; `within`: an indirect
// jump, which may land anywhere in the run). Either returns false to stop.
// `ignores(step, regs)`: the direct call at `step` never reads `regs`.
// False when the walk was stopped or ran out of budget.
template <typename Use, typename Leaves, typename Ignores>
bool follow(const Unit& u, size_t from, uint16_t held, uint16_t copies, Use use, Leaves leaves, Ignores ignores) {
    std::vector<std::vector<uint16_t>> seen(u.steps.size());
    std::vector<std::pair<size_t, uint16_t>> work{{from, held}};
    size_t budget = kWalkBudget;
    while (!work.empty()) {
        auto [i, t] = work.back();
        work.pop_back();
        for (;;) {
            if (t == 0) break;
            if (i >= u.steps.size()) {
                if (!leaves(i, false)) return false;
                break;
            }
            auto& at = seen[i];
            if (std::find(at.begin(), at.end(), t) != at.end()) break;
            at.push_back(t);
            if (budget-- == 0) return false;
            const Step& s = u.steps[i];
            const uint16_t read = uint16_t(s.reads & t);
            int dst = -1, src = -1;
            bool copied = false;
            if (read) {
                if (((copies & 1) && copy_of(s, 64, dst, src)) || ((copies & 2) && copy_of(s, 32, dst, src)))
                    copied = ((t >> src) & 1) && read == bit(src);
                if (!copied && !use(i, read)) return false;
            }
            // A partial write keeps part of the value in a register: a use.
            if (const uint16_t partial = uint16_t(s.changes & ~s.writes & t); partial && !use(i, partial)) return false;
            t = uint16_t(t & ~s.changes);
            if (copied) t |= bit(dst);
            bool next = true;
            switch (s.flow) {
                case Flow::Next:
                    i++;
                    break;
                case Flow::Call:
                case Flow::IndirectCall:
                    if (const uint16_t args = uint16_t(t & kArguments);
                        args && !(s.flow == Flow::Call && ignores(s, args)) && !leaves(i, false))
                        return false;
                    t = uint16_t(t & ~kVolatile);
                    i++;
                    break;
                case Flow::Return:
                    if ((t & 1) && !leaves(i, false)) return false;
                    next = false;
                    break;
                case Flow::Branch: {
                    const int64_t to = u.at(s.target);
                    if (to < 0) {
                        if (!leaves(i, false)) return false;
                        next = false;
                    } else {
                        i = size_t(to);
                    }
                    break;
                }
                case Flow::ConditionalBranch: {
                    const int64_t to = u.at(s.target);
                    if (to < 0) {
                        if (!leaves(i, false)) return false;
                    } else {
                        work.emplace_back(size_t(to), t);
                    }
                    i++;
                    break;
                }
                case Flow::IndirectBranch:
                    if (!leaves(i, true)) return false;
                    next = false;
                    break;
                case Flow::Interrupt:
                case Flow::Exception:
                    // The path ends (a breakpoint, a fast fail, an undefined
                    // instruction): nothing after reads the value.
                    next = false;
                    break;
                default:
                    if (!leaves(i, false)) return false;
                    next = false;
                    break;
            }
            if (!next) break;
        }
    }
    return true;
}

// Which argument registers each function called directly may read before
// writing them (all four when that cannot be told).
class Callees {
public:
    Callees(const uint8_t* code, size_t len, uint32_t rva, const std::vector<Function>& fs)
        : code_(code), len_(len), rva_(rva), fs_(fs) {}

    uint16_t reads(uint64_t callee) {
        if (const auto it = cache_.find(callee); it != cache_.end()) return it->second;
        const uint16_t r = compute(callee);
        cache_.emplace(callee, r);
        return r;
    }

private:
    uint16_t compute(uint64_t callee) {
        if (callee < rva_ || callee >= uint64_t(rva_) + len_) return kArguments;
        const auto it =
            std::partition_point(fs_.begin(), fs_.end(), [&](const Function& f) { return f.begin <= callee; });
        if (it == fs_.begin() || (it - 1)->begin != callee || uint64_t((it - 1)->end) > uint64_t(rva_) + len_)
            return kArguments;
        decode_unit(code_, (it - 1)->begin - rva_, (it - 1)->end - rva_, rva_, false, unit_);
        const Unit& u = unit_;
        uint16_t out = 0;
        std::vector<std::vector<uint16_t>> seen(u.steps.size());
        std::vector<std::pair<size_t, uint16_t>> work{{0, kArguments}};
        size_t budget = kWalkBudget;
        while (!work.empty() && out != kArguments) {
            auto [i, t] = work.back();
            work.pop_back();
            for (;;) {
                if (t == 0) break;
                if (i >= u.steps.size() || budget-- == 0) {
                    out |= t;
                    break;
                }
                auto& at = seen[i];
                if (std::find(at.begin(), at.end(), t) != at.end()) break;
                at.push_back(t);
                const Step& s = u.steps[i];
                // `xor r, r` and `sub r, r` read nothing.
                const bool zeroing = (s.mnemonic == ZYDIS_MNEMONIC_XOR || s.mnemonic == ZYDIS_MNEMONIC_SUB) &&
                                     s.visible == 2 && s.reg0 >= 0 && s.reg0 == s.reg1 && s.mem_at < 0;
                if (!zeroing) out |= uint16_t(s.reads & t);
                t = uint16_t(t & ~s.writes);
                bool next = true;
                switch (s.flow) {
                    case Flow::Next:
                        i++;
                        break;
                    case Flow::Call:
                    case Flow::IndirectCall:
                        out |= t;
                        next = false;
                        break;
                    case Flow::Return:
                    case Flow::Interrupt:
                    case Flow::Exception:
                        next = false;
                        break;
                    case Flow::Branch: {
                        const int64_t to = u.at(s.target);
                        if (to < 0) {
                            out |= t;
                            next = false;
                        } else {
                            i = size_t(to);
                        }
                        break;
                    }
                    case Flow::ConditionalBranch: {
                        const int64_t to = u.at(s.target);
                        if (to < 0)
                            out |= t;
                        else
                            work.emplace_back(size_t(to), t);
                        i++;
                        break;
                    }
                    default:
                        out |= t;
                        next = false;
                        break;
                }
                if (!next) break;
            }
        }
        if (!work.empty()) out = kArguments;
        return out;
    }

    const uint8_t* code_;
    size_t len_;
    uint32_t rva_;
    const std::vector<Function>& fs_;
    Unit unit_;
    std::unordered_map<uint64_t, uint16_t> cache_;
};

}  // namespace

std::vector<Function> functions(uintptr_t base) {
    std::vector<Function> out;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return out;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXCEPTION)
        return out;
    const IMAGE_DATA_DIRECTORY& d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (!d.VirtualAddress) return out;
    const auto* f = reinterpret_cast<const IMAGE_RUNTIME_FUNCTION_ENTRY*>(base + d.VirtualAddress);
    const size_t n = d.Size / sizeof(IMAGE_RUNTIME_FUNCTION_ENTRY);
    out.reserve(n);
    for (size_t k = 0; k < n; ++k)
        if (f[k].EndAddress > f[k].BeginAddress) out.push_back({f[k].BeginAddress, f[k].EndAddress});
    std::sort(out.begin(), out.end(), [](const Function& a, const Function& b) { return a.begin < b.begin; });
    return out;
}

namespace {

// The function holding `at` that lies whole in [rva, rva + len), if any:
// its index in `fs`.
int64_t function_of(const std::vector<Function>& fs, uint32_t at, uint32_t rva, size_t len) {
    const auto it = std::partition_point(fs.begin(), fs.end(), [&](const Function& f) { return f.begin <= at; });
    if (it == fs.begin()) return -1;
    const Function& f = *(it - 1);
    if (at < f.end && f.begin >= rva && uint64_t(f.end) <= uint64_t(rva) + len) return int64_t(it - fs.begin()) - 1;
    return -1;
}

}  // namespace

void guards(uint8_t* code, size_t len, uint32_t rva, uint32_t index, const std::vector<Function>& fs,
            std::vector<size_t>& leave, Counts& counts) {
    const uint8_t* found = std::search(code, code + len, std::begin(kInitBytes), std::end(kInitBytes));
    if (found == code + len) return;
    const uint64_t init = uint64_t(rva) + size_t(found - code);
    // The functions that call it.
    std::vector<size_t> callers;
    for (size_t pos = 0; pos + 5 <= len; ++pos) {
        if (code[pos] != 0xE8) continue;
        int32_t rel;
        std::memcpy(&rel, code + pos + 1, 4);
        if (uint64_t(int64_t(rva) + int64_t(pos) + 5 + rel) != init) continue;
        if (const int64_t f = function_of(fs, uint32_t(rva + pos), rva, len); f >= 0) callers.push_back(size_t(f));
    }
    std::sort(callers.begin(), callers.end());
    callers.erase(std::unique(callers.begin(), callers.end()), callers.end());

    Unit u;
    for (const size_t fi : callers) {
        const Function& f = fs[fi];
        decode_unit(code, f.begin - rva, f.end - rva, rva, false, u);
        // Where an indirect jump may land is not known.
        if (u.indirect) continue;
        const std::vector<Step>& st = u.steps;
        for (size_t k = 0; k + 1 < st.size(); ++k) {
            const Step& cmp = st[k];
            // `cmp byte [base + disp32], imm8` with the offset in 8 bits.
            if (cmp.mnemonic != ZYDIS_MNEMONIC_CMP || cmp.visible != 2 || cmp.mem_at != 0 || cmp.size0 != 8 ||
                cmp.base < 0 || cmp.rip || cmp.indexed || cmp.segment || cmp.disp_size != 4 || !fits8(cmp.disp) ||
                !cmp.imm1)
                continue;
            const Step& j = st[k + 1];
            const bool in_line = j.mnemonic == ZYDIS_MNEMONIC_JNZ;
            if (!in_line && j.mnemonic != ZYDIS_MNEMONIC_JZ) continue;
            // A: `jne after; call init; after:`. B: `je T; after:` with
            // `T: call init; jmp after` elsewhere.
            size_t pair;
            uint64_t after;
            int64_t back = -1;  // B: the jump back
            if (in_line) {
                if (k + 2 >= st.size() || st[k + 2].flow != Flow::Call || st[k + 2].target != init) continue;
                after = st[k + 2].ip + st[k + 2].len;
                if (j.target != after) continue;
                pair = k + 3;
            } else {
                const int64_t t = u.at(j.target);
                if (t <= 0 || size_t(t) + 1 >= st.size()) continue;
                const Step& before = st[size_t(t) - 1];
                const bool falls_in = before.flow == Flow::Next || before.flow == Flow::Call ||
                                      before.flow == Flow::IndirectCall || before.flow == Flow::ConditionalBranch;
                after = j.ip + j.len;
                const Step& call = st[size_t(t)];
                const Step& jmp = st[size_t(t) + 1];
                const uint8_t op = code[size_t(jmp.ip - rva)];
                if (falls_in || call.flow != Flow::Call || call.target != init || jmp.flow != Flow::Branch ||
                    jmp.target != after || !((jmp.len == 2 && op == 0xEB) || (jmp.len == 5 && op == 0xE9)))
                    continue;
                const auto came = u.targets.find(j.target);
                if (came == u.targets.end() || came->second != 1) continue;
                back = t + 1;
                pair = k + 2;
            }
            ++counts.guards;
            if (pair + 1 >= st.size()) continue;
            const Step& load = st[pair];
            const int nr = gs_load(code, len, rva, load);
            if (nr < 0 || !self_deref(code, size_t(st[pair + 1].ip - rva), st[pair + 1], nr)) continue;
            const uint64_t start = cmp.ip, end = st[pair + 1].ip + st[pair + 1].len;
            // Only the branch that comes back lands inside.
            if (!none_land(u, start, end, after, 1)) continue;
            if (u.targets.count(after) == 0 || u.targets.at(after) != 1) continue;
            // The new code: the compare, the branch, (A: the call,) the load.
            uint8_t out[64];
            size_t n = put_compare(out, cmp.base, int8_t(cmp.disp), uint8_t(cmp.imm));
            uint64_t inline_at;
            if (in_line) {
                const uint8_t jne_short[2] = {0x75, 0x05};
                std::memcpy(out + n, jne_short, 2);
                n += 2;
                const uint8_t call_op[1] = {0xE8};
                n += put_rel32(out + n, call_op, 1, start + n, init);
                inline_at = start + n;
            } else {
                const int64_t rel8 = int64_t(j.target) - int64_t(start + n + 2);
                if (fits8(rel8)) {
                    out[n++] = 0x74;
                    out[n++] = uint8_t(int8_t(rel8));
                } else {
                    const uint8_t je_op[2] = {0x0F, 0x84};
                    n += put_rel32(out + n, je_op, 2, start + n, j.target);
                }
                inline_at = start + n;
                const Step& jmp = st[size_t(back)];
                if (jmp.len == 2 && !fits8(int64_t(inline_at) - int64_t(jmp.ip + 2))) continue;
            }
            n += put_inline(out + n, nr, index);
            if (start + n > end) continue;
            // Placed: the bytes, the rest no-ops, (B: the jump back retargeted).
            const size_t off = size_t(start - rva);
            std::memcpy(code + off, out, n);
            fill_nops(code + off + n, size_t(end - start) - n);
            if (!in_line) {
                const Step& jmp = st[size_t(back)];
                uint8_t* at = code + size_t(jmp.ip - rva);
                if (jmp.len == 2) {
                    at[1] = uint8_t(int8_t(int64_t(inline_at) - int64_t(jmp.ip + 2)));
                } else {
                    const int32_t rel = int32_t(int64_t(inline_at) - int64_t(jmp.ip + 5));
                    std::memcpy(at + 1, &rel, 4);
                }
            }
            leave.push_back(size_t(inline_at - rva));
            ++counts.loads_inline;
            k = pair + 1;
        }
    }
    std::sort(leave.begin(), leave.end());
}

bool keep_index(const uint8_t* code, size_t len, uint32_t rva, uint32_t index_rva, const std::vector<Function>& fs,
                const std::vector<size_t>& leave, std::vector<size_t>& native, std::vector<Rewrite>& rewrites,
                Counts& counts, std::string& why) {
    // The functions holding a load (or the runs outside every function that
    // start at one) and the functions holding a read of `_tls_index`.
    std::vector<size_t> units;                         // by index in `fs`
    std::vector<std::pair<size_t, size_t>> loose;      // (offset, where its run must end)
    for (size_t pos = 0; pos + kLoadLen <= len;) {
        if (gs_load(code, len, pos) < 0 || std::binary_search(leave.begin(), leave.end(), pos)) {
            pos += gs_load(code, len, pos) < 0 ? 1 : kLoadLen;
            continue;
        }
        const uint32_t at = uint32_t(rva + pos);
        if (const int64_t f = function_of(fs, at, rva, len); f >= 0) {
            units.push_back(size_t(f));
        } else {
            const auto next = std::partition_point(fs.begin(), fs.end(), [&](const Function& g) { return g.begin <= at; });
            const size_t gap_end =
                next != fs.end() ? size_t(std::min<uint64_t>(next->begin, uint64_t(rva) + len) - rva) : len;
            if (gap_end < pos + kLoadLen) {
                why = "a load at image+" + hex(at) + " runs into a function";
                return false;
            }
            loose.emplace_back(pos, gap_end);
        }
        pos += kLoadLen;
    }
    // Every 32-bit displacement that would reach `_tls_index` from the end
    // of an instruction (no immediate after it, or one of 1, 2 or 4 bytes).
    std::vector<uint64_t> index_refs;
    for (size_t pos = 0; pos + 4 <= len; ++pos) {
        int32_t disp;
        std::memcpy(&disp, code + pos, 4);
        for (const size_t tail : {size_t(0), size_t(1), size_t(2), size_t(4)}) {
            if (int64_t(rva) + int64_t(pos) + 4 + int64_t(tail) + disp != int64_t(index_rva)) continue;
            const uint32_t at = uint32_t(rva + pos);
            const int64_t f = function_of(fs, at, rva, len);
            if (f < 0) {
                why = "a displacement at image+" + hex(at) + " that may read _tls_index lies outside every function";
                return false;
            }
            units.push_back(size_t(f));
            index_refs.push_back(at);
        }
    }
    std::sort(units.begin(), units.end());
    units.erase(std::unique(units.begin(), units.end()), units.end());
    std::sort(index_refs.begin(), index_refs.end());

    std::vector<size_t> found_native;
    std::vector<Rewrite> found_rewrites;
    size_t index_reads = 0;
    Callees callees(code, len, rva, fs);
    const auto ignores = [&](const Step& s, uint16_t regs) { return (callees.reads(s.target) & regs) == 0; };
    // `whole_end`: where the run's code ends (it may decode only up to
    // something that is not code).
    const auto unit_pass = [&](const Unit& u, uint64_t whole_end) -> bool {
        const size_t n = u.steps.size();
        // Every reference to `_tls_index` in the run must be a decoded
        // `mov r32, [rip + _tls_index]`.
        if (!u.steps.empty()) {
            const uint64_t lo = u.steps.front().ip, hi = u.steps.back().ip + u.steps.back().len;
            for (auto it = std::lower_bound(index_refs.begin(), index_refs.end(), lo);
                 it != index_refs.end() && *it < whole_end; ++it) {
                if (*it >= hi) {
                    why = "the function holding image+" + hex(*it) + " does not decode that far";
                    return false;
                }
                const auto holder = std::upper_bound(u.steps.begin(), u.steps.end(), *it,
                                                     [](uint64_t v, const Step& s) { return v < s.ip; });
                if (holder == u.steps.begin()) continue;
                const Step& s = *(holder - 1);
                if (*it >= s.ip + s.len) continue;
                // A displacement field that reaches it, not just its bytes.
                if (s.rip && s.rip_to == index_rva && index_read(s, index_rva) < 0) {
                    why = "image+" + hex(s.ip) + " uses _tls_index other than as a 32-bit load";
                    return false;
                }
            }
        }
        const std::vector<Held> held = held_on_every_path(u, code, len, rva, index_rva);
        // The reads of the index: each must reach only `[array + index*8]`
        // reads with the index and the array held on every path there.
        std::vector<uint8_t> proven(n, 0);
        for (size_t k = 0; k < n; ++k) {
            const int r = index_read(u.steps[k], index_rva);
            if (r < 0) continue;
            ++index_reads;
            std::string bad;
            const bool walked = follow(
                u, k + 1, bit(r), 3,
                [&](size_t i, uint16_t read) {
                    const Step& s = u.steps[i];
                    if (scaled(s) && read == bit(s.index) && ((held[i].index >> s.index) & 1) &&
                        ((held[i].array >> s.base) & 1)) {
                        proven[i] = 1;
                        return true;
                    }
                    bad = "_tls_index's value read at image+" + hex(s.ip) + " other than as [array + index*8]";
                    return false;
                },
                [&](size_t i, bool) {
                    bad = "_tls_index's value leaves what can be followed at image+" +
                          hex(i < n ? u.steps[i].ip : u.steps.back().ip);
                    return false;
                },
                ignores);
            if (!walked) {
                why = bad.empty() ? "a read of _tls_index at image+" + hex(u.steps[k].ip) + " runs too far" : bad;
                return false;
            }
        }
        // The loads, followed: which proven reads each reaches, and whether
        // it reaches anything else.
        struct Site {
            size_t step;
            std::vector<size_t> reads;
            bool thunk = false;
            bool anywhere = false;  // went through an indirect jump: may reach any read of the run
        };
        std::vector<Site> sites;
        for (size_t k = 0; k < n; ++k) {
            const int g = gs_load(code, len, rva, u.steps[k]);
            if (g < 0 || std::binary_search(leave.begin(), leave.end(), size_t(u.steps[k].ip - rva))) continue;
            Site site{k, {}, false, false};
            const bool walked = follow(
                u, k + 1, bit(g), 1,
                [&](size_t i, uint16_t read) {
                    const Step& s = u.steps[i];
                    if (proven[i] && read == bit(s.base))
                        site.reads.push_back(i);
                    else
                        site.thunk = true;
                    return true;
                },
                [&](size_t, bool within) {
                    site.thunk = true;
                    site.anywhere |= within;
                    return true;
                },
                ignores);
            if (!walked) {
                why = "a load at image+" + hex(u.steps[k].ip) + " runs too far";
                return false;
            }
            std::sort(site.reads.begin(), site.reads.end());
            site.reads.erase(std::unique(site.reads.begin(), site.reads.end()), site.reads.end());
            sites.push_back(std::move(site));
        }
        // Loads outside every function decode only up to padding: every
        // load in them is in `sites`, and nothing else reads the index there.
        // A read a thunk call's result reaches: every load reaching it is a
        // thunk call too, until nothing changes.
        std::vector<uint8_t> by_thunk(n, 0);
        for (const Site& s : sites)
            if (s.anywhere)
                for (size_t i = 0; i < n; ++i) by_thunk[i] |= proven[i];
        for (bool changed = true; changed;) {
            changed = false;
            for (const Site& s : sites)
                if (s.thunk)
                    for (const size_t i : s.reads) by_thunk[i] = 1;
            for (Site& s : sites)
                if (!s.thunk)
                    for (const size_t i : s.reads)
                        if (by_thunk[i]) {
                            s.thunk = true;
                            changed = true;
                            break;
                        }
        }
        for (const Site& s : sites)
            if (!s.thunk) found_native.push_back(size_t(u.steps[s.step].ip - rva));
        for (size_t i = 0; i < n; ++i)
            if (by_thunk[i]) {
                const Step& s = u.steps[i];
                found_rewrites.push_back({size_t(s.ip - rva), s.len, uint8_t(s.reg0), uint8_t(s.base)});
            }
        return true;
    };

    Unit u;
    for (const size_t fi : units) {
        const Function& f = fs[fi];
        // Up to the first thing that does not decode, if any: a path into
        // the rest counts as leaving the run.
        decode_unit(code, f.begin - rva, f.end - rva, rva, false, u);
        if (!unit_pass(u, f.end)) return false;
    }
    for (size_t k = 0; k < loose.size();) {
        const auto [start, gap_end] = loose[k];
        decode_unit(code, start, gap_end, rva, true, u);
        const size_t end = u.steps.empty() ? start : size_t(u.steps.back().ip + u.steps.back().len - rva);
        // Every load in the run must be an instruction of it.
        for (k++; k < loose.size() && loose[k].first < end; k++)
            if (u.at(uint64_t(rva) + loose[k].first) < 0) {
                why = "a load at image+" + hex(uint64_t(rva) + loose[k].first) + " is not an instruction start";
                return false;
            }
        if (!unit_pass(u, uint64_t(rva) + end)) return false;
    }
    std::sort(found_native.begin(), found_native.end());
    found_native.erase(std::unique(found_native.begin(), found_native.end()), found_native.end());
    native.insert(native.end(), found_native.begin(), found_native.end());
    rewrites.insert(rewrites.end(), found_rewrites.begin(), found_rewrites.end());
    counts.index_reads += index_reads;
    counts.loads_native += found_native.size();
    counts.reads_rewritten += found_rewrites.size();
    return true;
}

void apply(uint8_t* code, const Rewrite& r) {
    const uint8_t hi_d = (r.dst >> 3) & 1, lo_d = r.dst & 7;
    const uint8_t hi_b = (r.base >> 3) & 1, lo_b = r.base & 7;
    const uint8_t rex = uint8_t(0x48 | (hi_d << 2) | hi_b);
    uint8_t* at = code + r.at;
    size_t written;
    if (lo_b == 4) {
        // [rsp] and [r12]: a SIB byte.
        const uint8_t b[4] = {rex, 0x8B, uint8_t((lo_d << 3) | 4), 0x24};
        std::memcpy(at, b, 4);
        written = 4;
    } else if (lo_b == 5) {
        // [rbp] and [r13]: a zero byte displacement.
        const uint8_t b[4] = {rex, 0x8B, uint8_t(0x40 | (lo_d << 3) | 5), 0x00};
        std::memcpy(at, b, 4);
        written = 4;
    } else {
        const uint8_t b[3] = {rex, 0x8B, uint8_t((lo_d << 3) | lo_b)};
        std::memcpy(at, b, 3);
        written = 3;
    }
    if (written < r.len) fill_nops(at + written, r.len - written);
}

}  // namespace vicious::loader::tlspass
