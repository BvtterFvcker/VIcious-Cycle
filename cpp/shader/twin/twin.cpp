// Console wave64 compute programs on hosts of 32-lane waves, exactly: each
// host lane runs two console lanes (twin.h).
#include "shader/twin/twin.h"

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

#include "shader/emit/env.h"
#include "shader/gfx10/isa.h"
#include "shader/ir/ir.h"
#include "shader/spill/spill.h"
#include "shader/twin/bases.h"

namespace vicious::shader::twin {
namespace {

using gfx10::Encoding;
using gfx10::Fields;
using gfx10::Instruction;
using gfx10::Operand;

// Why a program or an instruction is not rewritten: static text.
using Why = const char*;

// Where the rewrite of one instruction (or the program) stops.
struct Stop {
    Why why;
};
[[noreturn]] void stop(Why why) { throw Stop{why}; }

constexpr uint8_t kNull = gfx10::kNull;
constexpr uint8_t kVccLo = 106;
constexpr uint8_t kVccHi = 107;
constexpr uint8_t kExecLo = 126;
constexpr uint8_t kExecHi = 127;
// M0, the index of the M0-relative moves.
constexpr uint8_t kM0 = 124;
// SCC among the console register codes of Copy (no SGPR has this code).
constexpr uint8_t kScc = 253;
// VGPRs past the twins the rewrite uses itself.
constexpr uint16_t kTempVgprs = 2;
// The VGPRs a host program may name.
constexpr uint16_t kMaxVgprs = 256;

// ---- the console program's instructions ----

std::string_view name_of(const Instruction& inst) { return gfx10::opcode_name(inst.encoding, inst.opcode); }

Fields fields_of(const Instruction& inst) { return gfx10::fields(gfx10::view_of(inst), true); }

bool present(const Operand& o) { return o.kind != VICIOUS_GFX10_OP_NONE; }
bool scalar_op(const Operand& o) { return o.kind == VICIOUS_GFX10_OP_SCALAR; }
bool const_op(const Operand& o) { return o.kind == VICIOUS_GFX10_OP_CONST; }

bool starts(std::string_view s, std::string_view p) { return s.starts_with(p); }
bool ends(std::string_view s, std::string_view p) { return s.ends_with(p); }
bool has(std::string_view s, std::string_view p) { return s.find(p) != std::string_view::npos; }

// The registers `inst` reads and writes, as the IR takes them; none for an
// instruction the IR drops or refuses.
bool machine_effects(const Instruction& inst, uint16_t vgprs, std::vector<ir::Reg>& reads,
                     std::vector<ir::Reg>& writes) {
    const std::string_view name = name_of(inst);
    if (name.data() == nullptr || name.empty()) return false;
    ir::Error error;
    return ir::effects(inst, fields_of(inst), name, 2, vgprs, reads, writes, error) == 0;
}

bool holds(const std::vector<ir::Reg>& regs, ir::Reg r) { return std::find(regs.begin(), regs.end(), r) != regs.end(); }

// ---- writing machine code ----

// Which console half a copy of a vector instruction runs for.
enum class Half : uint8_t {
    // Lanes 0-31: the registers as they are.
    A,
    // Lanes 32-63: the twins; VCC's upper dword named where the console's
    // instruction names VCC (an implicit VCC as an explicit vcc_hi).
    B,
    // Lanes 32-63 with VCC's dwords swapped around the copy, for an implicit
    // VCC no other encoding can name (DPP and SDWA forms, v_div_fmas).
    BSwap,
};

// What vector_copy stops with when the upper half needs Half::BSwap.
constexpr Why kNeedsSwap = "an implicit VCC only a swap names";

bool upper(Half half) { return half != Half::A; }

// A source operand to write: a 9-bit operand code (SGPR, inline constant,
// 256 + VGPR) or a literal.
struct Src {
    bool literal = false;
    uint32_t value = 0;
};

Src code(uint32_t c) { return Src{false, c}; }
Src literal(uint32_t x) { return Src{true, x}; }
Src sgpr(uint8_t c) { return code(c); }
Src vgpr(uint8_t v) { return code(256u + v); }

// An integer: inline when it can be, else a literal.
Src integer(int32_t k) {
    if (k >= 0 && k <= 64) return code(uint32_t(128 + k));
    if (k >= -16 && k <= -1) return code(uint32_t(192 - k));
    return literal(uint32_t(k));
}

uint32_t opcode(Encoding encoding, std::string_view name) {
    const auto op = gfx10::opcode_of(encoding, name);
    if (!op) throw ir::Panic{"the wave64 rewrite names an opcode the decoder's tables lack"};
    return *op;
}

// A branch still to resolve: the SOPP's word, where it goes (a console
// offset), the console instruction it is of.
struct Branch {
    size_t word;
    size_t target;
    size_t origin;
};

// A far jump still to resolve: the word of its s_getpc_b64, where it goes.
struct FarJump {
    size_t word;
    size_t target;
};

// An instruction whose VGPRs are moved: its first word, the destination
// base, the source base.
struct BaseAt {
    size_t word;
    uint16_t dst, src;
};

// Machine code being written, with the branches still to resolve.
struct Writer {
    std::vector<uint32_t> words;
    std::vector<Branch> branches;
    std::vector<FarJump> far;
    std::vector<BaseAt> bases;

    uint32_t field(Src s, std::optional<uint32_t>& lit) {
        if (!s.literal) return s.value;
        lit = s.value;
        return 255;
    }

    void finish(std::initializer_list<uint32_t> w, std::optional<uint32_t> lit) {
        words.insert(words.end(), w.begin(), w.end());
        if (lit) words.push_back(*lit);
    }

    void sop1(std::string_view name, uint8_t d, Src s) {
        std::optional<uint32_t> l;
        const uint32_t c = field(s, l);
        finish({0b1'0111'1101u << 23 | uint32_t(d) << 16 | opcode(Encoding::Sop1, name) << 8 | (c & 0xFF)}, l);
    }

    void sop2(std::string_view name, uint8_t d, Src a, Src b) {
        std::optional<uint32_t> l;
        const uint32_t fa = field(a, l);
        const uint32_t fb = field(b, l);
        finish({0b10u << 30 | opcode(Encoding::Sop2, name) << 23 | uint32_t(d) << 16 | (fb & 0xFF) << 8 | (fa & 0xFF)},
               l);
    }

    void sopc(std::string_view name, Src a, Src b) {
        std::optional<uint32_t> l;
        const uint32_t fa = field(a, l);
        const uint32_t fb = field(b, l);
        finish({0b1'0111'1110u << 23 | opcode(Encoding::Sopc, name) << 16 | (fb & 0xFF) << 8 | (fa & 0xFF)}, l);
    }

    void sopp(std::string_view name, uint16_t imm) {
        words.push_back(0b1'0111'1111u << 23 | opcode(Encoding::Sopp, name) << 16 | imm);
    }

    void branch(std::string_view name, size_t target, size_t origin) {
        branches.push_back(Branch{words.size(), target, origin});
        sopp(name, 0);
    }

    // The compiler's far jump through `p`, `p + 1` (five words, which the
    // decoder follows): s_getpc_b64, s_add_u32 of the distance, s_addc_u32
    // of its sign, s_setpc_b64.
    void far_jump(uint8_t p, size_t target) {
        far.push_back(FarJump{words.size(), target});
        sop1("s_getpc_b64", p, integer(0));
        sop2("s_add_u32", p, sgpr(p), literal(0));
        sop2("s_addc_u32", uint8_t(p + 1), sgpr(uint8_t(p + 1)), integer(0));
        sop1("s_setpc_b64", 0, sgpr(p));
    }

    void vop1(std::string_view name, uint8_t vd, Src s) {
        std::optional<uint32_t> l;
        const uint32_t c = field(s, l);
        finish({0b011'1111u << 25 | uint32_t(vd) << 17 | opcode(Encoding::Vop1, name) << 9 | c}, l);
    }

    // VOP3: `dst` is the VGPR or SGPR destination field, `sdst` bits 14:8
    // (VOP3B's scalar destination; 0 otherwise).
    void vop3(std::string_view name, uint8_t dst, uint8_t sdst, std::initializer_list<Src> s) {
        std::optional<uint32_t> l;
        uint32_t w1 = 0;
        uint32_t i = 0;
        for (const Src x : s) w1 |= field(x, l) << (9 * i++);
        const uint32_t w0 = 0b11'0101u << 26 | opcode(Encoding::Vop3, name) << 16 | uint32_t(sdst) << 8 | dst;
        finish({w0, w1}, l);
    }

    void raw(const std::vector<uint32_t>& w) { words.insert(words.end(), w.begin(), w.end()); }

    // The next instruction's VGPRs are moved: destinations by `dst`, sources
    // by `src` (gfx10::Instruction's VGPR bases).
    void based(uint16_t dst, uint16_t src) {
        if (dst != 0 || src != 0) bases.push_back(BaseAt{words.size(), dst, src});
    }
};

// ---- vector instructions: two copies ----

// What one copy of a vector instruction reads and writes of the console's
// scalar registers (by console register code), for ordering the copies.
struct Copy {
    std::vector<uint32_t> words;
    std::vector<uint8_t> reads;
    std::vector<uint8_t> writes;
};

bool meets(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    for (const uint8_t r : a)
        if (std::find(b.begin(), b.end(), r) != b.end()) return true;
    return false;
}

// A vector instruction's two copies.
struct Pair {
    Copy a, b;
    // Writes EXEC (a v_cmpx): the last of its run.
    bool exec = false;
    // Its upper copy is Half::BSwap's: VCC's dwords swap around it.
    bool vcc = false;
    // A run of its own: it writes memory (the halves would reorder other
    // accesses), or swaps VCC.
    bool store = false;
    // A run of its own whose upper copy goes first: the lower copy writes a
    // scalar the upper one reads (v_cmp_eq_i32 s[0:1], s0, v0 writes s0 with
    // lanes 0-31 and reads s0 for lanes 32-63), and the upper copy writes
    // none the lower one reads.
    bool upper_first = false;

    // Orders a pair whose lower copy writes what its upper copy reads.
    Pair& ordered() {
        if (meets(a.writes, b.reads)) {
            if (meets(b.writes, a.reads)) stop("a vector instruction whose halves each write what the other reads");
            upper_first = true;
        }
        return *this;
    }
};

// Spare registers of the rewrite.
struct Spares {
    // VGPR offset of the twins.
    uint8_t n = 0;
    // The console's EXEC (low dword; the high one follows).
    uint8_t e = 0;
    // SCC kept across a rewrite that changes it.
    uint8_t save = 0;
    // VCC's dwords trading places.
    uint8_t swap = 0;
    std::array<uint8_t, 3> t{};
    // A pair for far jumps.
    uint8_t jp = 0;
};

// The console's 1-dword scalar operand `c` read or written by a vector
// instruction's copy for `half`.
uint8_t data_code(uint8_t c, Half half, const Spares& x) {
    if (half == Half::A && c == kExecHi) return uint8_t(x.e + 1);
    if (upper(half) && c == kExecLo) return x.e;
    if (upper(half) && c == kExecHi) return kExecLo;
    if (half == Half::BSwap && c == kVccLo) return kVccHi;
    if (half == Half::BSwap && c == kVccHi) return kVccLo;
    return c;
}

// The dword of the console's lane mask at `c` (its low dword) that the copy
// for `half` reads or writes.
uint8_t mask_code(uint8_t c, Half half, const Spares& x) {
    if (c == kNull) return kNull;
    return half == Half::A ? data_code(c, half, x) : data_code(uint8_t(c + 1), half, x);
}

// The console code of the mask dword a copy for `half` uses (for ordering).
uint8_t mask_console(uint8_t c, Half half) { return half == Half::A ? c : uint8_t(c + 1); }

// A scalar operand code between runs of vector instructions: the console's
// EXEC is E.
uint8_t between(uint8_t c, const Spares& x) {
    if (c == kExecLo) return x.e;
    if (c == kExecHi) return uint8_t(x.e + 1);
    return c;
}

// A VGPR field of a copy for `half`: the machine word keeps the console's
// number, the upper half's copy names its twin through its VGPR base
// (Writer::based).
uint32_t twin_reg(uint32_t v, Half half, const Spares& x) {
    if (half == Half::A || v < x.n) return v;
    stop("a VGPR past the program's count");
}

// A 9-bit source field of a vector instruction's copy; `dwords` of data (a
// mask operand goes through mask9 instead).
uint32_t source9(uint32_t c9, uint8_t dwords, Half half, const Spares& x, Copy& copy) {
    if (c9 <= 127) {
        const uint8_t c = uint8_t(c9);
        if (c == kNull) return c9;
        if (dwords == 1) {
            copy.reads.push_back(c);
            return data_code(c, half, x);
        }
        for (uint8_t i = 0; i < dwords; ++i) copy.reads.push_back(uint8_t(c + i));
        if (c == kExecLo) return x.e;
        if (c == kVccLo && half == Half::BSwap) stop("VCC as 64-bit data of a vector instruction");
        return c9;
    }
    if (c9 == 251 || c9 == 252 || c9 == 254) stop("vccz, execz or lds_direct as an operand");
    if (c9 == 253) {
        copy.reads.push_back(kScc);
        return c9;
    }
    if (c9 <= 255) return c9;
    return 256 + twin_reg(c9 - 256, half, x);
}

// A mask source field (carry-in, v_cndmask_b32's selector).
uint32_t mask9(uint32_t c9, Half half, const Spares& x, Copy& copy) {
    if (c9 <= 127) {
        const uint8_t c = uint8_t(c9);
        if (c != kNull) copy.reads.push_back(mask_console(c, half));
        return mask_code(c, half, x);
    }
    // An inline integer sign-extends to 64 bits, a literal zero-extends.
    if (c9 == 128) return c9;
    if ((c9 >= 129 && c9 <= 192) || c9 == 255) return upper(half) ? 128 : c9;
    if (c9 >= 193 && c9 <= 208) return c9;
    stop("a float or special constant as a lane mask");
}

// The copy of VALU instruction `inst` for `half`.
Copy vector_copy(const Instruction& inst, std::string_view name, Half half, const Spares& x, Pair& t) {
    const Fields v = fields_of(inst);
    Copy copy;
    std::vector<uint32_t> w = inst.words;
    const bool carry_in = ends(name, "_co_ci_u32") || name == "v_cndmask_b32";
    const auto dwords = [&](size_t i) -> uint8_t {
        if (i < v.list_len && i < VICIOUS_GFX10_LIST &&
            (v.list[i].kind == VICIOUS_GFX10_OP_SCALAR || v.list[i].kind == VICIOUS_GFX10_OP_VECTOR))
            return v.list[i].b;
        return 1;
    };
    const auto vcc_dword = [&](Copy& c) { c.reads.push_back(mask_console(kVccLo, half)); };
    switch (inst.encoding) {
        case Encoding::Vop1:
        case Encoding::Vop2:
        case Encoding::Vopc: {
            const uint32_t src0 = w[0] & 0x1FF;
            const bool two = inst.encoding != Encoding::Vop1;
            bool vsrc1_sgpr = false;
            if (src0 == 0xF9) {
                uint32_t ext = w[1];
                uint32_t c0 = ext & 0xFF;
                c0 = (ext >> 23 & 1) == 1 ? source9(c0, dwords(0), half, x, copy) & 0xFF : twin_reg(c0, half, x);
                ext = (ext & ~0xFFu) | c0;
                vsrc1_sgpr = (ext >> 31 & 1) == 1;
                if (inst.encoding == Encoding::Vopc && starts(name, "v_cmpx")) {
                    // GFX10: a compare into EXEC writes EXEC only, in SDWA as
                    // in its other forms (v_cmpx_lt_u32 exec, v4, s20
                    // src0_sel:WORD_0)
                    if ((ext >> 15 & 1) == 1) stop("an SDWA v_cmpx with a scalar destination");
                    t.exec = true;
                } else if (inst.encoding == Encoding::Vopc) {
                    if ((ext >> 15 & 1) == 1) {
                        const uint8_t d = uint8_t(ext >> 8 & 0x7F);
                        if (d != kNull) copy.writes.push_back(mask_console(d, half));
                        ext = (ext & ~(0x7Fu << 8)) | uint32_t(mask_code(d, half, x)) << 8;
                    } else {
                        copy.writes.push_back(mask_console(kVccLo, half));
                        // VCC's upper dword as the explicit destination
                        if (half == Half::B) ext = (ext & ~(0xFFu << 8)) | (1u << 15 | uint32_t(kVccHi) << 8);
                    }
                }
                w[1] = ext;
            } else if (src0 == 0xFA || src0 == 0xE9 || src0 == 0xEA) {
                const uint32_t ext = w[1];
                w[1] = (ext & ~0xFFu) | twin_reg(ext & 0xFF, half, x);
            } else {
                w[0] = (w[0] & ~0x1FFu) | source9(src0, dwords(0), half, x, copy);
            }
            if (two) {
                uint32_t c1 = w[0] >> 9 & 0xFF;
                c1 = vsrc1_sgpr ? source9(c1, dwords(1), half, x, copy) & 0xFF : twin_reg(c1, half, x);
                w[0] = (w[0] & ~(0xFFu << 9)) | c1 << 9;
            }
            if (inst.encoding == Encoding::Vopc) {
                if (src0 != 0xF9) {
                    if (starts(name, "v_cmpx"))
                        t.exec = true;
                    else
                        copy.writes.push_back(mask_console(kVccLo, half));
                }
            } else {
                const uint32_t d = w[0] >> 17 & 0xFF;
                w[0] = (w[0] & ~(0xFFu << 17)) | twin_reg(d, half, x) << 17;
            }
            if (inst.encoding == Encoding::Vop2 && carry_in) {
                vcc_dword(copy);
                if (ends(name, "_co_ci_u32")) copy.writes.push_back(mask_console(kVccLo, half));
            }
            break;
        }
        case Encoding::Vop3:
        case Encoding::Vop3p: {
            const bool vop3 = inst.encoding == Encoding::Vop3;
            const bool compare = vop3 && inst.opcode < 0x100;
            const uint32_t d = w[0] & 0xFF;
            if (compare) {
                const uint8_t d8 = uint8_t(d);
                if (starts(name, "v_cmpx")) {
                    // (GFX10: the destination field names EXEC)
                    if (d8 != kExecLo) stop("a VOP3 v_cmpx with another destination");
                    t.exec = true;
                    w[0] = (w[0] & ~0xFFu) | mask_code(d8, half, x);
                } else {
                    if (d8 == kExecLo) t.exec = true;
                    if (d8 != kNull) copy.writes.push_back(mask_console(d8, half));
                    w[0] = (w[0] & ~0xFFu) | mask_code(d8, half, x);
                }
            } else {
                w[0] = (w[0] & ~0xFFu) | twin_reg(d, half, x);
            }
            if (vop3 && present(v.carry)) {
                const uint8_t s = uint8_t(w[0] >> 8 & 0x7F);
                if (s == kExecLo) stop("a carry into EXEC");
                if (s != kNull) copy.writes.push_back(mask_console(s, half));
                w[0] = (w[0] & ~(0x7Fu << 8)) | uint32_t(mask_code(s, half, x)) << 8;
            }
            uint32_t w1 = w[1];
            const size_t sources = std::min<size_t>(std::min<size_t>(v.list_len, VICIOUS_GFX10_LIST), 3);
            for (size_t i = 0; i < sources; ++i) {
                if (v.list[i].kind == VICIOUS_GFX10_OP_ATTR) stop("an interpolation");
                const uint32_t f = w1 >> (9 * i) & 0x1FF;
                const uint32_t g = vop3 && i == 2 && carry_in ? mask9(f, half, x, copy)
                                                              : source9(f, dwords(i), half, x, copy);
                w1 = (w1 & ~(0x1FFu << (9 * i))) | g << (9 * i);
            }
            w[1] = w1;
            // a literal mask operand became an inline 0: the literal goes
            // with it
            if (w.size() == 3 && (w1 & 0x1FF) != 255 && (w1 >> 9 & 0x1FF) != 255 && (w1 >> 18 & 0x1FF) != 255)
                w.resize(2);
            break;
        }
        default:
            throw ir::Panic{"the wave64 rewrite's vector copy of another encoding"};
    }
    if (starts(name, "v_div_fmas")) {
        if (half == Half::B) stop(kNeedsSwap);
        vcc_dword(copy);
    }
    // The upper half of an implicit VCC (a VOPC destination, VOP2's carry or
    // selector): the VOP3 form, which names VCC's upper dword.
    bool implicit = false;
    if (inst.encoding == Encoding::Vopc) implicit = !starts(name, "v_cmpx") && (w[0] & 0x1FF) != 0xF9;
    if (inst.encoding == Encoding::Vop2) implicit = carry_in;
    if (half == Half::B && implicit) {
        const uint32_t src0 = w[0] & 0x1FF;
        if (src0 == 0xF9 || src0 == 0xFA || src0 == 0xE9 || src0 == 0xEA) stop(kNeedsSwap);
        const auto op = gfx10::opcode_of(Encoding::Vop3, name);
        if (!op) stop("an opcode without a VOP3 form");
        const uint32_t vsrc1 = 256 + (w[0] >> 9 & 0xFF);
        const uint32_t hi = kVccHi;
        uint32_t dst, sdst, src2;
        if (inst.encoding == Encoding::Vopc) {
            dst = hi;
            sdst = 0;
            src2 = 0;
        } else if (ends(name, "_co_ci_u32")) {
            dst = w[0] >> 17 & 0xFF;
            sdst = hi;
            src2 = hi;
        } else {
            dst = w[0] >> 17 & 0xFF;
            sdst = 0;
            src2 = hi;
        }
        std::vector<uint32_t> v3 = {0b11'0101u << 26 | uint32_t(*op) << 16 | sdst << 8 | dst,
                                    src0 | vsrc1 << 9 | src2 << 18};
        if (src0 == 255) v3.push_back(w[1]);
        w = std::move(v3);
    }
    copy.words = std::move(w);
    return copy;
}

// v_mbcnt_lo/hi_u32_b32 d, mask, add (VOP3): lane t's count of the mask's
// bits below it. Lanes 0-31 count the low dword's (the instruction as it is)
// and nothing of the high; lanes 32-63 all 32 bits of the low dword
// (v_bcnt_u32_b32) and the high dword's below t (a low count of it).
Pair mbcnt(const Instruction& inst, std::string_view name, const Spares& x) {
    if (inst.encoding != Encoding::Vop3) stop("a v_mbcnt outside VOP3");
    Pair t;
    const std::vector<uint32_t>& w = inst.words;
    const std::optional<uint32_t> lit = w.size() > 2 ? std::optional<uint32_t>(w[2]) : std::nullopt;
    const auto src = [&](uint32_t c) { return c == 255 ? literal(lit.value_or(0)) : code(c); };
    const uint8_t d = uint8_t(w[0] & 0xFF);
    const uint32_t f0 = w[1] & 0x1FF, f1 = w[1] >> 9 & 0x1FF;
    const bool hi = name == "v_mbcnt_hi_u32_b32";
    for (const Half half : {Half::A, Half::B}) {
        Copy copy;
        const uint32_t s0 = source9(f0, 1, half, x, copy);
        const uint32_t s1 = source9(f1, 1, half, x, copy);
        const uint8_t vd = uint8_t(twin_reg(d, half, x));
        Writer a;
        if (half == Half::A && !hi)
            a.vop3("v_mbcnt_lo_u32_b32", vd, 0, {src(s0), src(s1)});
        else if (half == Half::A)
            a.vop1("v_mov_b32", vd, src(s1));
        else if (!hi)
            a.vop3("v_bcnt_u32_b32", vd, 0, {src(s0), src(s1)});
        else
            a.vop3("v_mbcnt_lo_u32_b32", vd, 0, {src(s0), src(s1)});
        copy.words = std::move(a.words);
        (half == Half::A ? t.a : t.b) = std::move(copy);
    }
    return t;
}

// Whether a vector memory instruction writes memory (LDS included).
bool writes_memory(const Instruction& inst, std::string_view name) {
    switch (inst.encoding) {
        case Encoding::Ds: return !(starts(name, "ds_read") || starts(name, "ds_swizzle"));
        case Encoding::Mubuf:
        case Encoding::Mtbuf:
        case Encoding::Flat:
        case Encoding::Global:
        case Encoding::Scratch: return !has(name, "_load_");
        case Encoding::Mimg:
            return !(starts(name, "image_load") || starts(name, "image_sample") || starts(name, "image_gather") ||
                     starts(name, "image_get_") || starts(name, "image_bvh"));
        default: return false;
    }
}

// The copy of vector memory instruction `inst` for `half`: its VGPRs moved
// to the twins for the upper half.
Copy memory_copy(const Instruction& inst, std::string_view name, Half half, const Spares& x) {
    std::vector<uint32_t> w = inst.words;
    const auto byte = [&](size_t i, uint32_t shift) {
        const uint32_t v = twin_reg(w.at(i) >> shift & 0xFF, half, x);
        w[i] = (w[i] & ~(0xFFu << shift)) | v << shift;
    };
    std::vector<uint8_t> reads;
    const auto check = [&](const Operand& op) {
        if (!scalar_op(op)) return;
        if (op.a == kExecLo || op.a == kExecHi || op.a == kVccLo || op.a == kVccHi)
            stop("EXEC or VCC as a memory instruction's operand");
        if (op.a != kNull)
            for (uint8_t c = op.a; c < uint8_t(op.a + op.b); ++c) reads.push_back(c);
    };
    const Fields f = fields_of(inst);
    switch (f.form) {
        case VICIOUS_GFX10_F_DS:
            if (f.gds || has(name, "addtid") || starts(name, "ds_gws") || name == "ds_append" ||
                name == "ds_consume" || name == "ds_ordered_count")
                stop("an LDS operation on the wave's lanes or the GDS");
            if (has(name, "permute")) stop("ds_(b)permute");
            if (present(f.addr)) byte(1, 0);
            for (uint32_t k = 0; k < f.list_len && k < VICIOUS_GFX10_LIST; ++k) byte(1, 8 + 8 * k);
            if (present(f.dst)) byte(1, 24);
            break;
        case VICIOUS_GFX10_F_BUFFER:
            if (f.lds) stop("a buffer load into LDS");
            check(f.soffset);
            check(f.rsrc);
            if (f.offen || f.idxen) byte(1, 0);
            if (present(f.data)) byte(1, 8);
            break;
        case VICIOUS_GFX10_F_IMAGE:
            check(f.rsrc);
            if (present(f.sampler)) check(f.sampler);
            byte(1, 8);
            byte(1, 0);
            for (uint32_t i = 1; i < f.list_len && i < VICIOUS_GFX10_LIST; ++i)
                byte(2 + (i - 1) / 4, 8 * ((i - 1) % 4));
            break;
        case VICIOUS_GFX10_F_FLAT:
            if (f.lds || inst.encoding == Encoding::Scratch) stop("scratch or an LDS load through FLAT");
            if (present(f.saddr)) check(f.saddr);
            if (present(f.addr)) byte(1, 0);
            if (present(f.data)) byte(1, 8);
            if (present(f.dst)) byte(1, 24);
            break;
        default:
            stop("an export or interpolation");
    }
    return Copy{std::move(w), std::move(reads), {}};
}

// ---- scalar instructions ----

// The bitwise 64-bit scalar operations, which act on each dword alone.
constexpr std::string_view kSplit[] = {
    "s_mov_b64", "s_cmov_b64", "s_not_b64",  "s_wqm_b64",  "s_cselect_b64", "s_and_b64", "s_or_b64",
    "s_xor_b64", "s_andn2_b64", "s_orn2_b64", "s_nand_b64", "s_nor_b64",     "s_xnor_b64",
};

bool split(std::string_view name) { return std::find(std::begin(kSplit), std::end(kSplit), name) != std::end(kSplit); }

// `name` with its _b64 made _b32.
std::string as_b32(std::string_view name) {
    std::string s(name);
    for (size_t at = s.find("_b64"); at != std::string::npos; at = s.find("_b64", at + 4)) s.replace(at, 4, "_b32");
    return s;
}

// The two dwords of a 64-bit scalar source (inline integers sign-extend,
// literals zero-extend).
std::pair<Src, Src> halves(const Operand& op, const Spares& x) {
    if (scalar_op(op)) {
        if (op.a == kNull) return {sgpr(kNull), sgpr(kNull)};
        const uint8_t c = between(op.a, x);
        return {sgpr(c), sgpr(uint8_t(c + 1))};
    }
    if (const_op(op) && op.a >= 128 && op.a <= 192) return {code(op.a), integer(0)};
    if (const_op(op) && op.a >= 193 && op.a <= 208) return {code(op.a), integer(-1)};
    if (op.kind == VICIOUS_GFX10_OP_LITERAL) return {literal(op.value), integer(0)};
    stop("a float or special constant as a 64-bit scalar operand");
}

// A 1-dword scalar source between runs.
Src source1(const Operand& op, const Spares& x) {
    if (scalar_op(op)) return sgpr(between(op.a, x));
    if (const_op(op)) {
        if (op.a == 251 || op.a == 252 || op.a == 254) stop("vccz, execz or lds_direct as an operand");
        return code(op.a);
    }
    if (op.kind == VICIOUS_GFX10_OP_LITERAL) return literal(op.value);
    stop("an operand a scalar instruction cannot have");
}

uint8_t dst_code(const Operand& op) {
    if (!scalar_op(op)) stop("a scalar instruction without its destination");
    return op.a;
}

const Operand* first_source(const Fields& f) { return f.list_len > 0 ? &f.list[0] : nullptr; }

const Operand& need(const Operand* op) {
    if (!op) stop("an operand");
    return *op;
}

// SCC liveness before and after each instruction of `list` (in offset
// order).
std::pair<std::vector<bool>, std::vector<bool>> scc_live(const std::vector<Instruction>& list,
                                                         const std::vector<std::vector<size_t>>& succs,
                                                         uint16_t vgprs) {
    const size_t n = list.size();
    std::vector<bool> reads(n, false), writes(n, false);
    std::vector<ir::Reg> r, w;
    for (size_t i = 0; i < n; ++i) {
        if (machine_effects(list[i], vgprs, r, w)) {
            reads[i] = holds(r, ir::kScc);
            writes[i] = holds(w, ir::kScc);
        }
        // (SCC as a VALU operand is not an IR read of it in every form)
        const Fields f = fields_of(list[i]);
        if (f.form == VICIOUS_GFX10_F_VALU)
            for (uint32_t k = 0; k < f.list_len && k < VICIOUS_GFX10_LIST; ++k)
                if (const_op(f.list[k]) && f.list[k].a == 253) reads[i] = true;
    }
    std::vector<bool> live_in(n, false), live_out(n, false);
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = n; i-- > 0;) {
            bool out = false;
            for (const size_t s : succs[i]) out = out || live_in[s];
            const bool in = reads[i] || (out && !writes[i]);
            if (out != live_out[i] || in != live_in[i]) {
                live_out[i] = out;
                live_in[i] = in;
                changed = true;
            }
        }
    }
    return {live_in, live_out};
}

// ---- the rewrite ----

// The rewrite's state: the code so far and the run of vector instructions
// not yet written.
struct Rewriter {
    Spares x;
    Writer out;
    std::vector<Pair> run;
    const std::vector<Instruction>& list;
    // s_getpc_b64 fix-ups: (literal word, console offset, word of the getpc).
    std::vector<std::array<size_t, 3>> getpc;
    // EXEC may not be E.lo | E.hi (see settle).
    bool dirty = false;
    // Scalar code wrote E since EXEC was last E.lo | E.hi.
    bool e_written = false;
    // Console instructions whose branches are far jumps.
    const std::unordered_set<size_t>& far;

    // EXEC back to E.lo | E.hi, the lanes of either half, where SCC is free.
    // (Not for the program's sake: scalar code never reads EXEC. For
    // structurisation's: a mask written while EXEC holds every lane that has
    // it is one a ballot where it is written gives in full.) Where scalar
    // code wrote E since, E's dwords are then ANDed with EXEC: the same
    // values, now written where EXEC holds all their lanes.
    void settle(bool live) {
        if (dirty && !live) {
            const uint8_t e = x.e;
            out.sop2("s_or_b32", kExecLo, sgpr(e), sgpr(uint8_t(e + 1)));
            if (e_written) {
                out.sop2("s_and_b32", e, sgpr(e), sgpr(kExecLo));
                out.sop2("s_and_b32", uint8_t(e + 1), sgpr(uint8_t(e + 1)), sgpr(kExecLo));
                e_written = false;
            }
            dirty = false;
        }
    }

    // A branch of console instruction `origin` to `target`; a far jump where
    // `origin` is in `far` (SCC must then be free after it).
    void jump(std::string_view name, size_t target, size_t origin, bool live) {
        if (!far.contains(origin)) {
            out.branch(name, target, origin);
            return;
        }
        if (live) stop("a far branch where SCC is live");
        if (name != "s_branch") {
            std::string_view inverse;
            if (name == "s_cbranch_scc0") inverse = "s_cbranch_scc1";
            else if (name == "s_cbranch_scc1") inverse = "s_cbranch_scc0";
            else if (name == "s_cbranch_execz") inverse = "s_cbranch_execnz";
            else if (name == "s_cbranch_execnz") inverse = "s_cbranch_execz";
            else if (name == "s_cbranch_vccz") inverse = "s_cbranch_vccnz";
            else if (name == "s_cbranch_vccnz") inverse = "s_cbranch_vccz";
            else stop("a far branch of another kind");
            out.sopp(inverse, 5);
        }
        out.far_jump(x.jp, target);
    }

    void save(bool live) {
        if (live) out.sop2("s_cselect_b32", x.save, integer(1), integer(0));
    }

    void restore(bool live) {
        if (live) out.sopc("s_cmp_lg_u32", sgpr(x.save), integer(0));
    }

    void swap_vcc() {
        out.sop1("s_mov_b32", x.swap, sgpr(kVccLo));
        out.sop1("s_mov_b32", kVccLo, sgpr(kVccHi));
        out.sop1("s_mov_b32", kVccHi, sgpr(x.swap));
    }

    // Whether scalar instruction `inst` can go ahead of the run not yet
    // written: it is plain scalar arithmetic or a scalar load that neither
    // reads what the run writes nor writes what it reads or writes (EXEC,
    // which every vector instruction reads, included).
    bool independent(const Instruction& inst, std::string_view name) const {
        if (run.empty()) return true;
        bool plain = false;
        switch (inst.encoding) {
            case Encoding::Sop1:
            case Encoding::Sop2:
            case Encoding::Sopc:
            case Encoding::Sopk:
                plain = !(has(name, "exec") || name == "s_getpc_b64" || name == "s_setpc_b64" ||
                          name == "s_call_b64" || name == "s_swappc_b64" || name == "s_rfe_b64" ||
                          starts(name, "s_setreg") || starts(name, "s_getreg") || starts(name, "s_movrel"));
                break;
            case Encoding::Smem: plain = starts(name, "s_load") || starts(name, "s_buffer_load"); break;
            default: break;
        }
        std::vector<ir::Reg> rr, ww;
        if (!plain || !machine_effects(inst, 0, rr, ww)) return false;
        const auto codes = [](const std::vector<ir::Reg>& regs) {
            std::vector<uint8_t> out;
            for (const ir::Reg reg : regs) {
                if (reg == ir::kScc) out.push_back(kScc);
                else if (ir::is_s(reg)) out.push_back(ir::number(reg));
            }
            return out;
        };
        const std::vector<uint8_t> r = codes(rr), w = codes(ww);
        // (nor SCC, which the rewrite of a scalar instruction may change and
        // restore only where the console reads it after that instruction)
        for (const uint8_t c : r)
            if (c == kExecLo || c == kExecHi) return false;
        for (const uint8_t c : w)
            if (c == kExecLo || c == kExecHi) return false;
        for (const Pair& t : run) {
            if (std::find(t.a.reads.begin(), t.a.reads.end(), kScc) != t.a.reads.end() ||
                std::find(t.b.reads.begin(), t.b.reads.end(), kScc) != t.b.reads.end())
                return false;
        }
        for (const Pair& t : run) {
            for (const Copy* s : {&t.a, &t.b}) {
                if (meets(s->writes, r) || meets(s->writes, w) || meets(s->reads, w)) return false;
            }
        }
        return true;
    }

    // Whether `t` can join the run without reordering what the console
    // orders.
    bool joins(const Pair& t) const {
        if (run.empty()) return true;
        if (t.store || t.upper_first) return false;
        for (const Pair& j : run)
            if (j.store || j.exec || j.upper_first) return false;
        for (const Pair& j : run)
            if (meets(t.a.writes, j.b.reads) || meets(t.a.writes, j.b.writes) || meets(j.b.writes, t.a.reads))
                return false;
        return true;
    }

    void push(Pair t) {
        if (!joins(t)) flush();
        const bool last = t.exec || t.store || t.upper_first;
        run.push_back(std::move(t));
        if (last) flush();
    }

    // Writes the run: lanes 0-31, then 32-63.
    void flush() {
        if (run.empty()) return;
        const std::vector<Pair> pairs = std::move(run);
        run.clear();
        bool exec = false, vcc = false, upper_first = false;
        for (const Pair& t : pairs) {
            exec = exec || t.exec;
            vcc = vcc || t.vcc;
            upper_first = upper_first || t.upper_first;
        }
        // (a pair whose upper copy goes first is a run of its own)
        if (upper_first) {
            upper_copies(pairs, exec, vcc);
            lower_copies(pairs, exec);
        } else {
            lower_copies(pairs, exec);
            upper_copies(pairs, exec, vcc);
        }
        dirty = true;
    }

    // A run's copies for lanes 0-31.
    void lower_copies(const std::vector<Pair>& pairs, bool exec) {
        out.sop1("s_mov_b32", kExecLo, sgpr(x.e));
        for (const Pair& t : pairs) out.raw(t.a.words);
        if (exec) out.sop1("s_mov_b32", x.e, sgpr(kExecLo));
    }

    // A run's copies for lanes 32-63 (with VCC's dwords swapped around them
    // for a Half::BSwap copy).
    void upper_copies(const std::vector<Pair>& pairs, bool exec, bool vcc) {
        if (vcc) swap_vcc();
        out.sop1("s_mov_b32", kExecLo, sgpr(uint8_t(x.e + 1)));
        const uint16_t n = x.n;
        for (const Pair& t : pairs) {
            out.based(n, n);
            out.raw(t.b.words);
        }
        if (exec) out.sop1("s_mov_b32", uint8_t(x.e + 1), sgpr(kExecLo));
        if (vcc) swap_vcc();
    }

    // Lane reads and writes: each half's lane is in its own twin.
    void lanes(const Instruction& inst, std::string_view name, bool live) {
        const Fields v = fields_of(inst);
        const uint8_t e = x.e;
        const uint16_t nb = x.n;
        const auto [t0, t1, t2] = x.t;
        std::optional<uint32_t> lit;
        const size_t at = inst.encoding == Encoding::Vop1 ? 1 : 2;
        if (inst.words.size() > at) lit = inst.words[at];
        const auto src = [&](const Operand& op) {
            if (op.kind == VICIOUS_GFX10_OP_LITERAL) return literal(lit.value_or(0));
            return source1(op, x);
        };
        const Operand* s0 = first_source(v);
        const Operand* s1 = v.list_len > 1 ? &v.list[1] : nullptr;
        if (name == "v_readfirstlane_b32") {
            const uint8_t d = between(dst_code(v.dst), x);
            if (!s0 || s0->kind != VICIOUS_GFX10_OP_VECTOR) {
                out.sop1("s_mov_b32", d, src(need(s0)));
                return;
            }
            const uint8_t reg = uint8_t(twin_reg(s0->a, Half::B, x));
            out.sop1("s_mov_b32", kExecLo, sgpr(e));
            out.vop1("v_readfirstlane_b32", t0, vgpr(reg));
            out.sop1("s_mov_b32", kExecLo, sgpr(uint8_t(e + 1)));
            out.based(0, nb);
            out.vop1("v_readfirstlane_b32", t1, vgpr(reg));
            save(live);
            out.sopc("s_cmp_lg_u32", sgpr(e), integer(0));
            out.sop2("s_cselect_b32", d, sgpr(t0), sgpr(t1));
            restore(live);
            dirty = true;
        } else if (name == "v_readlane_b32") {
            const uint8_t d = between(dst_code(v.dst), x);
            if (!s0 || s0->kind != VICIOUS_GFX10_OP_VECTOR) {
                out.sop1("s_mov_b32", d, src(need(s0)));
                return;
            }
            const uint8_t reg = uint8_t(twin_reg(s0->a, Half::B, x));
            if (s1 && const_op(*s1) && s1->a >= 128 && s1->a <= 192) {
                int32_t k = int32_t(s1->a - 128) & 63;
                if (k >= 32) {
                    out.based(0, nb);
                    k -= 32;
                }
                out.vop3("v_readlane_b32", d, 0, {vgpr(reg), integer(k)});
            } else if (s1 && scalar_op(*s1)) {
                const uint8_t l = between(s1->a, x);
                save(live);
                out.sop2("s_and_b32", t2, sgpr(l), integer(31));
                out.vop3("v_readlane_b32", t0, 0, {vgpr(reg), sgpr(t2)});
                out.based(0, nb);
                out.vop3("v_readlane_b32", t1, 0, {vgpr(reg), sgpr(t2)});
                out.sopc("s_bitcmp1_b32", sgpr(l), integer(5));
                out.sop2("s_cselect_b32", d, sgpr(t1), sgpr(t0));
                restore(live);
            } else {
                stop("a lane read of a lane given otherwise");
            }
        } else if (name == "v_writelane_b32") {
            if (v.dst.kind != VICIOUS_GFX10_OP_VECTOR) stop("a lane write outside a VGPR");
            const uint8_t reg = uint8_t(twin_reg(v.dst.a, Half::B, x));
            const Src s = src(need(s0));
            if (s1 && const_op(*s1) && s1->a >= 128 && s1->a <= 192) {
                int32_t k = int32_t(s1->a - 128) & 63;
                if (k >= 32) {
                    out.based(nb, 0);
                    k -= 32;
                }
                out.vop3("v_writelane_b32", reg, 0, {s, integer(k)});
            } else if (s1 && scalar_op(*s1)) {
                const uint8_t l = between(s1->a, x);
                save(live);
                out.sop2("s_and_b32", t2, sgpr(l), integer(31));
                out.vop3("v_readlane_b32", t0, 0, {vgpr(reg), sgpr(t2)});
                out.based(0, nb);
                out.vop3("v_readlane_b32", t1, 0, {vgpr(reg), sgpr(t2)});
                out.sopc("s_bitcmp1_b32", sgpr(l), integer(5));
                out.sop2("s_cselect_b32", t0, sgpr(t0), s);
                out.sop2("s_cselect_b32", t1, s, sgpr(t1));
                out.vop3("v_writelane_b32", reg, 0, {sgpr(t0), sgpr(t2)});
                out.based(nb, 0);
                out.vop3("v_writelane_b32", reg, 0, {sgpr(t1), sgpr(t2)});
                restore(live);
            } else {
                stop("a lane write to a lane given otherwise");
            }
        } else {
            throw ir::Panic{"the wave64 rewrite's lane access of another opcode"};
        }
    }

    // A scalar instruction (the console's EXEC renamed to E).
    void scalar_inst(size_t i, std::string_view name, bool live, const gfx10::Flow& flow) {
        const Instruction& inst = list[i];
        const uint8_t e = x.e;
        const auto [t0, t1, t2] = x.t;
        const size_t next = inst.offset + 4 * inst.words.size();
        const auto target = [&] {
            const int64_t delta = 4 * int64_t(int16_t(uint16_t(inst.words[0])));
            return size_t(int64_t(next) + delta);
        };
        if (inst.encoding == Encoding::Sopp) {
            if (name == "s_branch" || name == "s_cbranch_scc0" || name == "s_cbranch_scc1") {
                jump(name, target(), inst.offset, live);
            } else if (name == "s_cbranch_execz" || name == "s_cbranch_execnz" || name == "s_cbranch_vccz" ||
                       name == "s_cbranch_vccnz") {
                const size_t t = target();
                const bool exec = has(name, "exec");
                const uint8_t lo = exec ? e : kVccLo;
                const uint8_t hi = exec ? uint8_t(e + 1) : kVccHi;
                const bool zero = ends(name, "z") && !ends(name, "nz");
                const std::string_view zb = "s_cbranch_execz", nzb = "s_cbranch_execnz";
                if (!live) {
                    // (EXEC already is E.lo | E.hi after a settle)
                    if (lo != e || dirty) out.sop2("s_or_b32", kExecLo, sgpr(lo), sgpr(hi));
                    jump(zero ? zb : nzb, t, inst.offset, live);
                    dirty = lo != e;
                } else {
                    // (SCC stays the console's: one dword at a time)
                    out.sop1("s_mov_b32", kExecLo, sgpr(lo));
                    if (zero)
                        out.branch(nzb, next, inst.offset);
                    else
                        jump(nzb, t, inst.offset, live);
                    out.sop1("s_mov_b32", kExecLo, sgpr(hi));
                    jump(zero ? zb : nzb, t, inst.offset, live);
                    dirty = true;
                }
            } else if (starts(name, "s_cbranch")) {
                stop("a debug branch");
            } else if (name == "s_endpgm" || name == "s_endpgm_saved" || name == "s_code_end" || name == "s_barrier" ||
                       name == "s_icache_inv" || name == "s_sendmsg" || name == "s_sendmsghalt" ||
                       name == "s_wakeup" || name == "s_round_mode" || name == "s_denorm_mode" ||
                       name == "s_ttracedata") {
                out.raw(inst.words);
            } else {
                stop("a program-control instruction");
            }
            return;
        }
        const Fields f = fields_of(inst);
        if (inst.encoding == Encoding::Smem) {
            const auto bad = [](const Operand& op) { return scalar_op(op) && (op.a == kExecLo || op.a == kExecHi); };
            if (f.form == VICIOUS_GFX10_F_SMEM && (bad(f.data) || bad(f.base) || bad(f.soffset)))
                stop("EXEC as a scalar memory operand");
            out.raw(inst.words);
            return;
        }
        if (f.form != VICIOUS_GFX10_F_SOP) stop("an unexpected scalar encoding");
        if (name == "s_getpc_b64") {
            const uint8_t d = dst_code(f.dst);
            const size_t at = out.words.size();
            out.sop1("s_getpc_b64", d, integer(0));
            save(live);
            const size_t lit = out.words.size() + 1;
            out.sop2("s_add_u32", d, sgpr(d), literal(0));
            out.sop2("s_addc_u32", uint8_t(d + 1), sgpr(uint8_t(d + 1)), integer(0));
            restore(live);
            getpc.push_back({lit, inst.offset, at});
            return;
        }
        if (name == "s_setpc_b64") {
            if (flow.kind != gfx10::FlowKind::Jump) stop("an indirect jump");
            jump("s_branch", flow.target, inst.offset, live);
            return;
        }
        if (name == "s_call_b64" || name == "s_swappc_b64" || name == "s_rfe_b64" || starts(name, "s_movrel"))
            stop("a call or a relative register move");
        const Operand* op0 = first_source(f);
        const bool saveexec = ends(name, "_saveexec_b64");
        if (saveexec || ends(name, "_wrexec_b64")) {
            const std::string_view stem = name.substr(0, name.size() - (saveexec ? 13 : 11));
            const auto s = halves(need(op0), x);
            const uint8_t d = dst_code(f.dst);
            // (the operation, and whether EXEC is its first operand)
            std::string_view op;
            bool exec_first = false;
            if (stem == "s_and") op = "s_and_b32";
            else if (stem == "s_or") op = "s_or_b32";
            else if (stem == "s_xor") op = "s_xor_b32";
            else if (stem == "s_andn2") op = "s_andn2_b32";
            else if (stem == "s_orn2") op = "s_orn2_b32";
            else if (stem == "s_nand") op = "s_nand_b32";
            else if (stem == "s_nor") op = "s_nor_b32";
            else if (stem == "s_xnor") op = "s_xnor_b32";
            else if (stem == "s_andn1") op = "s_andn2_b32", exec_first = true;
            else if (stem == "s_orn1") op = "s_orn2_b32", exec_first = true;
            else stop("an EXEC operation the rewrite does not know");
            for (int k = 0; k < 2; ++k) {
                const uint8_t tk = k == 0 ? t0 : t1;
                const Src sk = k == 0 ? s.first : s.second;
                const Src ek = sgpr(uint8_t(e + k));
                if (exec_first)
                    out.sop2(op, tk, ek, sk);
                else
                    out.sop2(op, tk, sk, ek);
            }
            const std::optional<uint8_t> dd = d == kNull ? std::nullopt : std::optional<uint8_t>(between(d, x));
            if (saveexec && dd) {
                out.sop1("s_mov_b32", *dd, sgpr(e));
                out.sop1("s_mov_b32", uint8_t(*dd + 1), sgpr(uint8_t(e + 1)));
            }
            out.sop1("s_mov_b32", e, sgpr(t0));
            out.sop1("s_mov_b32", uint8_t(e + 1), sgpr(t1));
            if (!saveexec && dd) {
                out.sop1("s_mov_b32", *dd, sgpr(t0));
                out.sop1("s_mov_b32", uint8_t(*dd + 1), sgpr(t1));
            }
            if (live) out.sop2("s_or_b32", t2, sgpr(t0), sgpr(t1));
            return;
        }
        if (ends(name, "exec_b32")) stop("a wave32 EXEC operation in a wave64 program");
        if (split(name)) {
            const std::string op = as_b32(name);
            const uint8_t d = dst_code(f.dst);
            std::vector<ir::Reg> rr, ww;
            const bool scc = machine_effects(inst, 0, rr, ww) && holds(ww, ir::kScc);
            uint8_t dl = t0, dh = t1;
            if (d != kNull) {
                dl = between(d, x);
                dh = uint8_t(dl + 1);
            }
            std::vector<std::pair<Src, Src>> srcs;
            for (uint32_t k = 0; k < f.list_len && k < VICIOUS_GFX10_LIST; ++k) srcs.push_back(halves(f.list[k], x));
            for (int k = 0; k < 2; ++k) {
                const uint8_t dk = k == 0 ? dl : dh;
                const auto pick = [&](const std::pair<Src, Src>& p) { return k == 0 ? p.first : p.second; };
                if (inst.encoding == Encoding::Sop1 && srcs.size() == 1)
                    out.sop1(op, dk, pick(srcs[0]));
                else if (inst.encoding == Encoding::Sop2 && srcs.size() == 2)
                    out.sop2(op, dk, pick(srcs[0]), pick(srcs[1]));
                else
                    stop("a 64-bit operation of unexpected operands");
            }
            if (scc && live) out.sop2("s_or_b32", t2, sgpr(dl), sgpr(dh));
            return;
        }
        if (name == "s_bcnt1_i32_b64" || name == "s_bcnt0_i32_b64") {
            const auto [lo, hi] = halves(need(op0), x);
            const uint8_t d0 = dst_code(f.dst);
            if (d0 == kNull) stop("a count into null");
            const uint8_t d = between(d0, x);
            const std::string op = as_b32(name);
            out.sop1(op, t0, lo);
            out.sop1(op, t1, hi);
            out.sop2("s_add_u32", d, sgpr(t0), sgpr(t1));
            if (live) out.sopc("s_cmp_lg_u32", sgpr(d), integer(0));
            return;
        }
        if (name == "s_ff1_i32_b64") {
            const auto [lo, hi] = halves(need(op0), x);
            const uint8_t d0 = dst_code(f.dst);
            if (d0 == kNull) stop("a first bit into null");
            const uint8_t d = between(d0, x);
            save(live);
            out.sop1("s_ff1_i32_b32", t0, lo);
            out.sop1("s_ff1_i32_b32", t1, hi);
            // (-1 stays -1: no bit in either dword)
            out.sop2("s_or_b32", t1, sgpr(t1), integer(32));
            out.sopc("s_cmp_lg_u32", lo, integer(0));
            out.sop2("s_cselect_b32", d, sgpr(t0), sgpr(t1));
            restore(live);
            return;
        }
        // Anything else: the console's operation, EXEC renamed.
        std::vector<uint32_t> w = inst.words;
        const auto rename = [&](uint32_t word, uint32_t shift, uint32_t bits) {
            const uint32_t mask = (1u << bits) - 1;
            const uint32_t c = word >> shift & mask;
            uint32_t c2 = c;
            if ((c == 251 || c == 252 || c == 254) && bits == 8) stop("vccz, execz or lds_direct as an operand");
            if (c <= 127) c2 = between(uint8_t(c), x);
            return (word & ~(mask << shift)) | c2 << shift;
        };
        switch (inst.encoding) {
            case Encoding::Sop1:
                w[0] = rename(w[0], 16, 7);
                w[0] = rename(w[0], 0, 8);
                break;
            case Encoding::Sop2:
                w[0] = rename(w[0], 16, 7);
                w[0] = rename(w[0], 8, 8);
                w[0] = rename(w[0], 0, 8);
                break;
            case Encoding::Sopc:
                w[0] = rename(w[0], 8, 8);
                w[0] = rename(w[0], 0, 8);
                break;
            case Encoding::Sopk: w[0] = rename(w[0], 16, 7); break;
            default: stop("an unexpected scalar encoding");
        }
        // A 64-bit operation left whole on a mask reads it as a number: the
        // IR of a wave32 program reads each dword as a mask of its own, which
        // E's two dwords are.
        out.raw(w);
    }
};

// Picks the spare scalar registers no instruction of the program names: two
// even-aligned pairs, then five single ones.
std::pair<std::array<uint8_t, 2>, std::array<uint8_t, 5>> spare_sgprs(const std::vector<Instruction>& list) {
    std::array<bool, 128> used{};
    const auto mark = [&](const Operand& op) {
        if (!scalar_op(op) || op.a >= 128) return;
        for (unsigned c = op.a; c < std::min(unsigned(op.a) + op.b, 128u); ++c) used[c] = true;
    };
    for (const Instruction& inst : list) {
        const Fields f = fields_of(inst);
        switch (f.form) {
            case VICIOUS_GFX10_F_SOP:
                mark(f.dst);
                for (uint32_t k = 0; k < f.list_len && k < VICIOUS_GFX10_LIST; ++k) mark(f.list[k]);
                break;
            case VICIOUS_GFX10_F_SMEM:
                mark(f.data);
                mark(f.base);
                mark(f.soffset);
                break;
            case VICIOUS_GFX10_F_VALU:
                mark(f.dst);
                mark(f.carry);
                for (uint32_t k = 0; k < f.list_len && k < VICIOUS_GFX10_LIST; ++k) mark(f.list[k]);
                break;
            case VICIOUS_GFX10_F_BUFFER:
                mark(f.rsrc);
                mark(f.soffset);
                break;
            case VICIOUS_GFX10_F_IMAGE:
                mark(f.rsrc);
                mark(f.sampler);
                break;
            case VICIOUS_GFX10_F_FLAT: mark(f.saddr); break;
            default: break;
        }
    }
    // the trap temporaries first, then the SGPRs from the top
    std::vector<uint8_t> order;
    for (unsigned c = 108; c <= 123; ++c) order.push_back(uint8_t(c));
    for (int c = 105; c >= 0; --c) order.push_back(uint8_t(c));
    std::array<uint8_t, 2> pairs{};
    for (uint8_t& p : pairs) {
        const auto it = std::find_if(order.begin(), order.end(),
                                     [&](uint8_t c) { return c % 2 == 0 && c < 124 && !used[c] && !used[c + 1]; });
        if (it == order.end()) stop("no spare scalar pair");
        used[*it] = true;
        used[*it + 1] = true;
        p = *it;
    }
    std::array<uint8_t, 5> rest{};
    size_t k = 0;
    for (const uint8_t c : order) {
        if (k == rest.size()) break;
        if (!used[c]) {
            rest[k++] = c;
            used[c] = true;
        }
    }
    if (k < rest.size()) stop("no spare scalars");
    return {pairs, rest};
}

[[noreturn]] void refuse(size_t offset, Why why) { throw ir::unsupported(offset, why); }

// One writing of the rewritten code, with the console instructions in `far`
// branching through far jumps.
struct Written {
    std::vector<uint32_t> words;
    std::vector<std::array<size_t, 3>> getpc;
    // The console instructions whose branches did not reach.
    std::vector<size_t> short_of;
    std::vector<BaseAt> bases;
};

}  // namespace

bool relative_moves_on() {
    static const bool on = emit::switch_on("VICIOUS_WAVE_FOLDED_RELATIVE");
    return on;
}

Twinned rewrite(const native::NativeProgram& native) {
    const auto* cs = std::get_if<native::ComputeIo>(&native.io);
    if (!cs) refuse(0, "not a compute program");
    if (native.stage != native::HwStage::Cs || !native.wave64) refuse(0, "not a wave64 compute program");
    if (spill::is_spilled(native)) refuse(0, "a spilled user-data table");
    const std::vector<uint8_t> code = native.patched_code();
    std::vector<Instruction> list;
    gfx10::Refusal refusal;
    if (!gfx10::decode(code.data(), code.size(), list, refusal)) refuse(0, "code that does not decode");
    const uint16_t n = native.vgprs;
    if (n > 255 || 2 * n + kTempVgprs > kMaxVgprs || n == 0) refuse(0, "too many VGPRs for two lanes per host lane");
    const uint32_t tx = cs->threads[0], ty = cs->threads[1], tz = cs->threads[2];
    const uint32_t group = tx * ty * tz;
    if (group == 0) refuse(0, "an empty thread group");
    const uint8_t ids = cs->thread_id_vgprs();
    // console thread ids from the flat index: x, y by bit fields
    const auto pow2 = [](uint32_t k) { return k != 0 && (k & (k - 1)) == 0; };
    const bool flat_x = ty * tz == 1;
    if (!flat_x && !(pow2(tx) && (pow2(ty) || tz == 1)))
        refuse(0, "a thread group whose sides are not powers of two");
    const uint32_t host = (group + 63) / 64 * 32;

    // control flow: successors per instruction, block leaders
    std::unordered_map<size_t, size_t> index;
    for (size_t i = 0; i < list.size(); ++i) index.emplace(list[i].offset, i);
    std::vector<gfx10::View> views;
    views.reserve(list.size());
    for (const Instruction& inst : list) views.push_back(gfx10::view_of(inst));
    const gfx10::Before before = [&](size_t at) -> const gfx10::View* {
        const auto it = std::partition_point(views.begin(), views.end(),
                                             [&](const gfx10::View& v) { return v.offset < at; });
        return it == views.begin() ? nullptr : &*(it - 1);
    };
    std::vector<std::vector<size_t>> succs;
    std::vector<gfx10::Flow> flows;
    std::unordered_set<size_t> leaders;
    succs.reserve(list.size());
    flows.reserve(list.size());
    for (size_t i = 0; i < list.size(); ++i) {
        const Instruction& inst = list[i];
        gfx10::Flow flow;
        if (!gfx10::control(views[i], code.size(), before, flow, refusal))
            refuse(inst.offset, "control flow that does not decode");
        const size_t after = inst.offset + 4 * inst.words.size();
        std::vector<size_t> s;
        const auto add = [&](size_t at) {
            const auto it = index.find(at);
            if (it != index.end()) s.push_back(it->second);
        };
        switch (flow.kind) {
            case gfx10::FlowKind::Next: add(after); break;
            case gfx10::FlowKind::Stop: break;
            case gfx10::FlowKind::Jump: add(flow.target); break;
            case gfx10::FlowKind::Branch:
                add(flow.target);
                add(after);
                break;
        }
        if (flow.kind == gfx10::FlowKind::Jump || flow.kind == gfx10::FlowKind::Branch) leaders.insert(flow.target);
        if (flow.kind != gfx10::FlowKind::Next) leaders.insert(after);
        succs.push_back(std::move(s));
        flows.push_back(flow);
    }
    const auto [live_in, live] = scc_live(list, succs, n);

    Spares x;
    try {
        const auto [pairs, rest] = spare_sgprs(list);
        x.n = uint8_t(n);
        x.e = pairs[0];
        x.jp = pairs[1];
        x.save = rest[0];
        x.swap = rest[1];
        x.t = {rest[2], rest[3], rest[4]};
    } catch (const Stop& s) {
        refuse(0, s.why);
    }

    const auto write = [&](const std::unordered_set<size_t>& far) {
        Rewriter f{x, {}, {}, list, {}, group % 64 != 0, false, far};

        // Prologue: the console thread ids of both halves, and EXEC. The two
        // flat ids are VGPRs 2N and 2N + 1 (0 and 1 through a base of 2N).
        {
            Writer& o = f.out;
            const uint16_t nb = x.n, tb = uint16_t(2 * x.n);
            const uint8_t va = 0, vb = 1;
            o.based(tb, 0);
            o.vop1("v_mov_b32", vb, vgpr(0));
            o.based(tb, tb);
            o.vop3("v_lshrrev_b32", va, 0, {integer(5), vgpr(vb)});
            o.based(tb, tb);
            o.vop3("v_and_b32", vb, 0, {integer(31), vgpr(vb)});
            o.based(tb, tb);
            o.vop3("v_lshl_or_b32", va, 0, {vgpr(va), integer(6), vgpr(vb)});
            o.based(tb, tb);
            o.vop3("v_or_b32", vb, 0, {integer(32), vgpr(va)});
            // (each half's flat id, and the base of its copies of v0-v2)
            const std::array<std::pair<uint8_t, uint16_t>, 2> ids_of = {{{va, uint16_t(0)}, {vb, nb}}};
            for (const auto& [flat, base] : ids_of) {
                if (flat_x) {
                    o.based(base, tb);
                    o.vop1("v_mov_b32", 0, vgpr(flat));
                    continue;
                }
                const int32_t lx = int32_t(std::countr_zero(tx)), ly = int32_t(std::countr_zero(ty));
                if (ids >= 2) {
                    o.based(base, tb);
                    if (tz == 1)
                        o.vop3("v_lshrrev_b32", 1, 0, {integer(lx), vgpr(flat)});
                    else
                        o.vop3("v_bfe_u32", 1, 0, {vgpr(flat), integer(lx), integer(ly)});
                }
                if (ids >= 3) {
                    o.based(base, tb);
                    o.vop3("v_lshrrev_b32", 2, 0, {integer(lx + ly), vgpr(flat)});
                }
                o.based(base, tb);
                o.vop3("v_bfe_u32", 0, 0, {vgpr(flat), integer(0), integer(lx)});
            }
            if (group % 64 == 0) {
                o.sop1("s_mov_b32", x.e, sgpr(kExecLo));
                o.sop1("s_mov_b32", uint8_t(x.e + 1), sgpr(kExecLo));
            } else {
                o.based(0, tb);
                o.vop3("v_cmp_gt_u32", x.e, 0, {integer(int32_t(group)), vgpr(va)});
                o.based(0, tb);
                o.vop3("v_cmp_gt_u32", uint8_t(x.e + 1), 0, {integer(int32_t(group)), vgpr(vb)});
            }
        }

        std::unordered_map<size_t, size_t> at;
        for (size_t i = 0; i < list.size(); ++i) {
            const Instruction& inst = list[i];
            if (leaders.contains(inst.offset)) f.flush();
            at[inst.offset] = f.out.words.size();
            const std::string_view name = name_of(inst);
            if (name.data() == nullptr || name.empty()) refuse(inst.offset, "an unknown opcode");
            const bool dropped = name == "s_nop" || name == "s_inst_prefetch" || name == "s_clause" ||
                                 name == "s_setprio" || name == "s_sleep" || name == "v_nop" ||
                                 starts(name, "s_waitcnt");
            if (dropped) continue;
            try {
                switch (inst.encoding) {
                    case Encoding::Vop1:
                    case Encoding::Vop2:
                    case Encoding::Vopc:
                    case Encoding::Vop3:
                    case Encoding::Vop3p:
                        if (name == "v_readlane_b32" || name == "v_writelane_b32" || name == "v_readfirstlane_b32") {
                            f.flush();
                            f.lanes(inst, name, live[i]);
                        } else if (name == "v_mbcnt_lo_u32_b32" || name == "v_mbcnt_hi_u32_b32") {
                            f.push(mbcnt(inst, name, x));
                        } else if (name == "v_pipeflush" || name == "v_clrexcp") {
                        } else {
                            if (starts(name, "v_interp") || name == "v_movrelsd_2_b32" || name == "v_swaprel_b32" ||
                                (starts(name, "v_movrel") && !relative_moves_on()))
                                stop("an interpolation or a relative register move");
                            Pair t;
                            t.a = vector_copy(inst, name, Half::A, x, t);
                            try {
                                t.b = vector_copy(inst, name, Half::B, x, t);
                            } catch (const Stop& s) {
                                if (std::string_view(s.why) != kNeedsSwap) throw;
                                // a run of its own, VCC swapped around the
                                // upper half
                                t.vcc = true;
                                t.store = true;
                                t.b = vector_copy(inst, name, Half::BSwap, x, t);
                            }
                            if (starts(name, "v_movrel")) {
                                // v_movrels / v_movreld / v_movrelsd_b32: each copy indexes from its
                                // own registers (the upper copy's VGPR base moves the index's base to
                                // the twins), by the one M0 both halves share. A run of its own with
                                // M0 among its reads: no write of M0, and none of the registers it
                                // may index, moves across it.
                                t.store = true;
                                t.a.reads.push_back(kM0);
                                t.b.reads.push_back(kM0);
                            }
                            f.push(std::move(t.ordered()));
                        }
                        break;
                    case Encoding::Ds:
                    case Encoding::Mubuf:
                    case Encoding::Mtbuf:
                    case Encoding::Mimg:
                    case Encoding::Flat:
                    case Encoding::Global:
                    case Encoding::Scratch: {
                        Pair t;
                        t.a = memory_copy(inst, name, Half::A, x);
                        t.b = memory_copy(inst, name, Half::B, x);
                        t.store = writes_memory(inst, name);
                        f.push(std::move(t));
                        break;
                    }
                    case Encoding::Vintrp:
                    case Encoding::Exp: stop("an interpolation or export");
                    default: {
                        // A scalar instruction independent of the run not yet
                        // written goes ahead of it, which keeps runs long
                        // (fewer EXEC switches, less code).
                        if (!f.independent(inst, name)) f.flush();
                        f.settle(live_in[i]);
                        f.scalar_inst(i, name, live[i], flows[i]);
                        std::vector<ir::Reg> rr, ww;
                        if (machine_effects(inst, n, rr, ww) &&
                            (holds(ww, ir::S(kExecLo)) || holds(ww, ir::S(kExecHi)))) {
                            f.dirty = true;
                            f.e_written = true;
                        }
                        break;
                    }
                }
            } catch (const Stop& s) {
                refuse(inst.offset, s.why);
            }
        }
        f.flush();

        // branches; the console instructions whose branches do not reach
        Written r;
        r.words = std::move(f.out.words);
        for (const Branch& b : f.out.branches) {
            const auto to = at.find(b.target);
            if (to == at.end()) refuse(b.target, "a branch to code the rewrite did not reach");
            const int64_t delta = int64_t(to->second) - (int64_t(b.word) + 1);
            if (delta >= INT16_MIN && delta <= INT16_MAX)
                r.words[b.word] = (r.words[b.word] & 0xFFFF'0000u) | uint16_t(int16_t(delta));
            else
                r.short_of.push_back(b.origin);
        }
        for (const FarJump& j : f.out.far) {
            const auto to = at.find(j.target);
            if (to == at.end()) refuse(j.target, "a branch to code the rewrite did not reach");
            // from the address s_getpc_b64 gives, the next instruction's
            const int64_t delta = 4 * int64_t(to->second) - (4 * int64_t(j.word) + 4);
            r.words[j.word + 2] = uint32_t(delta);
            r.words[j.word + 3] = (r.words[j.word + 3] & ~0xFF00u) | (delta < 0 ? 193u : 128u) << 8;
        }
        r.getpc = std::move(f.getpc);
        r.bases = std::move(f.out.bases);
        return r;
    };
    std::unordered_set<size_t> far;
    Written w;
    for (;;) {
        w = write(far);
        if (w.short_of.empty()) break;
        if (far.size() > list.size()) refuse(0, "branches that do not settle");
        const size_t before_count = far.size();
        far.insert(w.short_of.begin(), w.short_of.end());
        // (a branch that does not reach though it is already a far jump's)
        if (far.size() == before_count) refuse(0, "branches that do not settle");
    }
    std::vector<uint32_t>& words = w.words;
    // the console's code after the program: what s_getpc_b64 addresses read
    if (!w.getpc.empty()) {
        while (words.size() % 64 != 0) words.push_back(0xBF9F'0000u);  // s_code_end
        const size_t base = 4 * words.size();
        for (const auto& [lit, offset, at] : w.getpc) words[lit] = uint32_t(base + offset - 4 * at);
        for (size_t b = 0; b + 4 <= code.size(); b += 4)
            words.push_back(uint32_t(code[b]) | uint32_t(code[b + 1]) << 8 | uint32_t(code[b + 2]) << 16 |
                            uint32_t(code[b + 3]) << 24);
    }
    // the VGPR bases of the upper halves' copies, last (bases.h)
    for (const BaseAt& b : w.bases) {
        words.push_back(uint32_t(4 * b.word));
        words.push_back(uint32_t(b.dst) | uint32_t(b.src) << 16);
    }
    words.push_back(uint32_t(w.bases.size()));
    words.push_back(kBasesMagic);

    Twinned out;
    native::NativeProgram& p = out.program;
    p.stage = native::HwStage::Cs;
    p.wave64 = false;
    p.vgprs = uint16_t(2 * n + kTempVgprs);
    p.layout = native.layout;
    p.used = native.used;
    native::ComputeIo io;
    io.rsrc2 = cs->rsrc2 & ~(3u << 11);
    io.threads = {host, 1, 1};
    p.io = io;
    p.code.reserve(4 * words.size());
    for (const uint32_t word : words)
        for (size_t b = 0; b < 4; ++b) p.code.push_back(uint8_t(word >> (8 * b)));
    out.console_vgprs = n;
    out.host_threads = host;
    return out;
}

}  // namespace vicious::shader::twin
