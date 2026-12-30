// One-to-one SSA form of a native program (decision 0003, step 1).
//
// Every machine instruction becomes one Inst, except scheduling-only ones
// (s_nop, s_waitcnt*, s_inst_prefetch...), which are dropped. Each register
// dword is a variable: a read names the Value it sees, a write defines a new
// one, and Phis merge values where control flow joins. Nothing is raised: an
// instruction keeps its opcode and decoded fields, so its exact semantics
// stay with it.
//
// Implicit operands are explicit: SCC, M0, and EXEC, which every vector
// instruction reads. A write to a VGPR also reads the register's old value,
// because lanes disabled in EXEC keep it.
//
// M0-relative VGPR access (v_movrels/d/sd_b32, v_swaprel_b32) names its
// operand's whole possible range: from the encoded register up to the
// program's VGPR count, all read (and all written, for a destination).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "shader/gfx10/isa.h"

namespace vicious::shader::ir {

// One register dword, by its index: scalar codes 0-255 as in a scalar
// operand (0-105 SGPRs, 106/107 VCC, 108-123 trap temporaries, 124 M0,
// 126/127 EXEC; from kParked up, scalars the compiler parked in VGPR lanes,
// which no machine instruction names), then SCC (256), then VGPRs 0-255.
// Index order is the order registers sort in.
using Reg = uint16_t;
constexpr Reg kScc = 256;
constexpr size_t kRegs = 256 + 1 + 256;
constexpr Reg S(unsigned code) { return Reg(code); }
constexpr Reg V(unsigned reg) { return Reg(257 + reg); }
constexpr bool is_s(Reg r) { return r < 256; }
constexpr bool is_v(Reg r) { return r > 256; }
// The scalar code or VGPR number of a register.
constexpr uint8_t number(Reg r) { return uint8_t(r < 256 ? r : r - 257); }

constexpr uint8_t kVcc = 106;
constexpr uint8_t kM0 = 124;
constexpr uint8_t kExec = 126;
// The first scalar code past the machine's (0-127).
constexpr uint8_t kParked = 128;

// An SSA value: the content of one register dword (SCC: one bit).
using Value = uint32_t;
// Placeholder before renaming, and "none" where a value may be absent.
constexpr Value kNone = UINT32_MAX;

using RegValue = std::pair<Reg, Value>;

enum class ExitKind : uint8_t { Jump, Branch, End, Indirect };

// Up to two successors, in order (a branch: taken, then not taken).
struct Successors {
    size_t at[2] = {0, 0};
    size_t count = 0;
    const size_t* begin() const { return at; }
    const size_t* end() const { return at + count; }
    size_t size() const { return count; }
    size_t operator[](size_t i) const { return at[i]; }
};

struct Exit {
    ExitKind kind = ExitKind::End;
    size_t a = 0;  // Jump: the target; Branch: taken
    size_t b = 0;  // Branch: not taken
    // s_endpgm and its variants: End. s_setpc_b64 to an address held in
    // registers (the handover to the next half of a merged stage): Indirect.

    static Exit jump(size_t t) { return Exit{ExitKind::Jump, t, 0}; }
    static Exit branch(size_t taken, size_t not_taken) { return Exit{ExitKind::Branch, taken, not_taken}; }
    Successors successors() const {
        Successors s;
        if (kind == ExitKind::Jump) {
            s.at[0] = a;
            s.count = 1;
        } else if (kind == ExitKind::Branch) {
            s.at[0] = a;
            s.at[1] = b;
            s.count = 2;
        }
        return s;
    }
    bool operator==(const Exit& o) const {
        if (kind != o.kind) return false;
        if (kind == ExitKind::Jump) return a == o.a;
        if (kind == ExitKind::Branch) return a == o.a && b == o.b;
        return true;
    }
};

struct Phi {
    Reg reg = 0;
    Value value = kNone;
    std::vector<Value> args;  // one per predecessor, in Block::preds order
};

struct Inst {
    gfx10::Instruction machine;
    gfx10::Fields fields{};
    std::string_view name;  // AMD's name; empty if unknown
    std::vector<RegValue> reads;   // every register dword read, with its value
    std::vector<RegValue> writes;  // every register dword written, with its value

    // The value `reg` holds when this reads it; kNone if it does not.
    Value read(Reg reg) const {
        for (const auto& r : reads)
            if (r.first == reg) return r.second;
        return kNone;
    }
    // The value this writes to `reg`; kNone if it does not.
    Value write(Reg reg) const {
        for (const auto& w : writes)
            if (w.first == reg) return w.second;
        return kNone;
    }
};

struct Block {
    size_t offset = 0;  // byte offset of the first machine instruction (shared by copies)
    std::vector<size_t> preds;
    std::vector<Phi> phis;
    std::vector<Inst> insts;
    Exit exit;
};

struct Program {
    bool wave64 = false;
    uint16_t vgprs = 0;  // VGPRs v0 up to this exist; bounds M0-relative access
    // In code order, then copies made to give every loop one entry; block 0
    // is the entry.
    std::vector<Block> blocks;
    // Registers read before any write, with their value on entry.
    std::vector<RegValue> inputs;
};

// A refusal: kind 1 malformed code (Isa), 2 valid code not handled yet
// (Unsupported). `text` is static (a literal or an opcode name).
struct Error {
    int kind = 0;
    size_t offset = 0;
    std::string_view text;
};

inline Error isa(size_t offset, std::string_view reason) { return Error{1, offset, reason}; }

// A broken invariant of the translator: thrown, and caught by the C
// interface (abi.cpp), which returns its text.
struct Panic {
    const char* text;
};
inline Error unsupported(size_t offset, std::string_view what) { return Error{2, offset, what}; }

// ---- operand fields (the decoder's raw form) -----------------------------------------

using Operand = gfx10::Operand;
using Fields = gfx10::Fields;

inline bool present(const Operand& o) { return o.kind != VICIOUS_GFX10_OP_NONE; }
inline Operand scalar(uint8_t code, uint8_t dwords) {
    Operand o{};
    o.kind = VICIOUS_GFX10_OP_SCALAR;
    o.a = code;
    o.b = dwords;
    return o;
}
inline Operand vector(uint8_t reg, uint8_t dwords) {
    Operand o{};
    o.kind = VICIOUS_GFX10_OP_VECTOR;
    o.a = reg;
    o.b = dwords;
    return o;
}
// A slot that always holds an operand: null stands in where it does not.
inline Operand must(const Operand& o) { return present(o) ? o : scalar(gfx10::kNull, 1); }
inline bool same(const Operand& a, const Operand& b) {
    return a.kind == b.kind && a.a == b.a && a.b == b.b && a.high == b.high && a.value == b.value;
}
// The operands of the list slot, absent ones left out.
std::vector<Operand> ops(const Fields& f);
inline bool is_scalar_form(const Fields& f) {
    return f.form == VICIOUS_GFX10_F_SOP || f.form == VICIOUS_GFX10_F_SOPP || f.form == VICIOUS_GFX10_F_SMEM;
}

inline bool starts(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
inline bool ends(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.substr(s.size() - p.size()) == p;
}
inline bool has(std::string_view s, std::string_view p) { return s.find(p) != std::string_view::npos; }

// ---- building ------------------------------------------------------------------------

// Decodes `code` and builds its SSA form; `vgprs` is the program's VGPR count.
bool build(const uint8_t* code, size_t len, bool wave64, uint16_t vgprs, Program& out, Error& error);

// The IR instruction of `machine`, as build makes it (values unset). 0: made;
// 1: the IR drops it; -1: refused.
int inst_of(gfx10::Instruction machine, bool wave64, uint16_t vgprs, Inst& out, Error& error);

// The registers an instruction reads and writes, one per dword. 0: done; 1:
// the IR drops it; -1: refused.
int effects(const gfx10::Instruction& inst, const Fields& fields, std::string_view name, uint8_t lanes,
            uint16_t vgprs, std::vector<Reg>& reads, std::vector<Reg>& writes, Error& error);

// The registers an instruction reads as operands: its reads without the old
// value of a VGPR it only writes (not for the lowering's own instructions,
// which the caller answers).
std::vector<Reg> operand_reads(const Inst& inst, bool wave64, uint16_t vgprs);

// ---- the graph -----------------------------------------------------------------------

// Recomputes every block's predecessors from the exits.
void link(std::vector<Block>& blocks);
std::vector<size_t> reverse_postorder(const std::vector<Block>& blocks);
// An edge to an earlier block in reverse postorder whose target does not
// dominate its source, if any: there the control flow is irreducible.
std::optional<std::pair<size_t, size_t>> irreducible_edge(const std::vector<Block>& blocks,
                                                          const std::vector<size_t>& order,
                                                          const std::vector<size_t>& index);
// Each block's immediate dominator (the entry's is itself, unreachable
// blocks' SIZE_MAX).
std::vector<size_t> idoms(const std::vector<Block>& blocks, const std::vector<size_t>& order,
                          const std::vector<size_t>& index);
// Node splitting before SSA: every loop gets one entry.
bool split_irreducible(std::vector<Block>& blocks, Error& error);
// SSA form anew after changing edges in a reducible graph.
Program rename(std::vector<Block> blocks, bool wave64, uint16_t vgprs);

// Blocks changed by the lowering (phis cleared, registers as before), in SSA
// form anew: predecessors recomputed, loops given one entry, renamed.
bool rebuilt(std::vector<Block> blocks, bool wave64, uint16_t vgprs, Program& out, Error& error);
// A copy of the join for each (predecessor, join, destination) edge.
bool thread_edges(const Program& p, const std::vector<size_t>& edges /* triples */, Program& out,
                  Error& error);

// The program without its early-outs (an s_cbranch_execz to a block that
// only ends the program), or none. `gone`: the program's stripped forms keep
// the branches they leave out as marks.
std::optional<Program> without_early_outs(const Program& p, bool gone);
// As without_early_outs, and without the branches that only skip a region
// when no lane is left for it; a skip stays whose region a wave with no lane
// would walk into a loop it never leaves.
std::optional<Program> without_skips(const Program& p, bool deep, bool gone);
// The program without the early-outs in front of its only group barrier, or
// none. A console wave that ends before the barrier is not waited for; a host
// thread has to come to it, so the waves with no lane left go on to it.
std::optional<Program> all_meet(const Program& p);

// The way out of a loop for a lane that has no part in it.
struct Way {
    size_t to = 0;      // the successor to take
    size_t header = 0;  // the innermost loop's header
    bool against = false;
};
std::vector<std::optional<Way>> ways(const Program& p);

// An s_cbranch_execz a stripped form left out.
struct Left {
    size_t block = 0;
    std::vector<bool> region;
    bool ends = false;
    std::optional<size_t> to;
};
std::vector<Left> left(const Program& p);

}  // namespace vicious::shader::ir
