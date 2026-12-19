// GFX10 machine code: instruction boundaries, encodings, opcode names,
// operand fields and SP3 text.
//
// Instructions are found by following control flow from offset 0, never by a
// linear sweep: compilers put data (constant tables) in the code region after
// the end of the program.
//
// The encoding is told by the top bits of the first dword:
//
//   0xxxxxxx  VOP2; 0111111 VOP1; 0111110 VOPC
//   10        SOP2; 1011 SOPK; 101111101 SOP1; 101111110 SOPC; 101111111 SOPP
//   110010 VINTRP  110011 VOP3P  110101 VOP3  110110 DS  110111 FLAT/GLOBAL/SCRATCH
//   111000 MUBUF   111010 MTBUF  111100 MIMG  111101 SMEM  111110 EXP
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bridge/shader.h"

namespace vicious::shader::gfx10 {

enum class Encoding : uint8_t {
    Sop2,
    Sopk,
    Sop1,
    Sopc,
    Sopp,
    Smem,
    Vop2,
    Vop1,
    Vopc,
    Vop3,
    Vop3p,
    Vintrp,
    Ds,
    Mubuf,
    Mtbuf,
    Mimg,
    Exp,
    Flat,
    Global,
    Scratch,
};

struct Instruction {
    size_t offset = 0;  // byte offset in the program
    Encoding encoding = Encoding::Sop2;
    uint16_t opcode = 0;
    std::vector<uint32_t> words;  // every dword, literals and extra dwords included
    // Added to the VGPR numbers `fields` gives: to the destinations, and to
    // the other operands. Machine words hold VGPRs 0-255; a program rewritten
    // to run two console lanes in each host lane (shader/twin) names the
    // upper lanes' copies of its VGPRs through these.
    uint16_t vgpr_base_dst = 0, vgpr_base_src = 0;
};

// A decoder refusal; `reason` is static text.
struct Refusal {
    size_t offset = 0;
    const char* reason = "";
};

enum class FlowKind : uint8_t { Next, Stop, Jump, Branch };

struct Flow {
    FlowKind kind = FlowKind::Next;
    size_t target = 0;
};

// An instruction's words as its owner holds them (decoded here or handed in).
struct View {
    size_t offset;
    Encoding encoding;
    uint16_t opcode;
    const uint32_t* words;
    size_t count;
    // The instruction's VGPR bases (Instruction).
    uint16_t vgpr_base_dst = 0, vgpr_base_src = 0;

    uint32_t word(size_t i) const { return i < count ? words[i] : 0; }
};

inline View view_of(const Instruction& inst) {
    return View{inst.offset,       inst.encoding, inst.opcode, inst.words.data(), inst.words.size(),
                inst.vgpr_base_dst, inst.vgpr_base_src};
}

// AMD's name for the opcode, or an empty view with a null data pointer.
std::string_view opcode_name(Encoding encoding, uint16_t opcode);

// The opcode `name` has in `encoding`, the inverse of opcode_name (VOP3:
// also the VOPC, VOP2 and VOP1 opcodes at their bases); none for a name the
// tables do not have there. For code a rewrite writes (shader/twin).
std::optional<uint16_t> opcode_of(Encoding encoding, std::string_view name);

// Every instruction reachable from offset 0, sorted by offset. False: refused.
bool decode(const uint8_t* code, size_t len, std::vector<Instruction>& out, Refusal& refusal);

// The decoded instruction with the highest offset below `at`, if any.
using Before = std::function<const View*(size_t at)>;

// Control flow after `inst`, far jumps resolved. False: refused.
bool control(const View& inst, size_t len, const Before& before, Flow& flow, Refusal& refusal);

// Operand codes.
constexpr uint8_t kNull = 125;  // no register; reads as 0
constexpr uint8_t kVcc = 106;
constexpr uint8_t kExec = 126;

using Operand = vicious_gfx10_operand_t;
using Fields = vicious_gfx10_fields_t;

// The operand fields; `wave64` sizes lane masks. VGPR numbers include the
// instruction's VGPR bases.
Fields fields(const View& inst, bool wave64);

// LDS opcodes on two addresses (`ds_read2_b32`...), with offset0/offset1.
bool ds_pair(std::string_view name);

// The instruction in SP3 syntax, e.g. `v_add_f32 v1, 0.5, v8`; branch
// targets are written `label_<byte offset>`.
std::string text(const View& inst, bool wave64);

std::string operand_text(const Operand& op);

}  // namespace vicious::shader::gfx10
