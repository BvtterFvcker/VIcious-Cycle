// One x86-64 instruction decoded by Zydis (third_party\zydis, 4.1.1, MIT),
// with what the loader asks of it:
// the instruction's end, its memory operand, its displacement field, where
// a relative branch goes, and how control leaves it.
#pragma once

#include <cstddef>
#include <cstdint>

#include <Zydis/Zydis.h>

namespace vicious::loader {

struct Insn {
    ZydisDecodedInstruction i;
    ZydisDecodedOperand op[ZYDIS_MAX_OPERAND_COUNT];
    ZyanStatus status = ZYDIS_STATUS_NO_MORE_DATA;
    uint64_t ip = 0;

    // A whole, valid instruction.
    bool ok() const { return ZYAN_SUCCESS(status); }
    // The bytes ended before the instruction did.
    bool no_more() const { return status == ZYDIS_STATUS_NO_MORE_DATA; }
    size_t len() const { return ok() ? i.length : 0; }
    uint64_t next() const { return ip + len(); }
    ZydisMnemonic mnemonic() const { return ok() ? i.mnemonic : ZYDIS_MNEMONIC_INVALID; }

    // The explicit operand `n`, if there is one.
    const ZydisDecodedOperand* visible(size_t n) const {
        return ok() && n < i.operand_count_visible ? &op[n] : nullptr;
    }
    bool is_reg(size_t n, ZydisRegister r) const {
        const ZydisDecodedOperand* o = visible(n);
        return o && o->type == ZYDIS_OPERAND_TYPE_REGISTER && o->reg.value == r;
    }
    ZydisRegister reg(size_t n) const {
        const ZydisDecodedOperand* o = visible(n);
        return o && o->type == ZYDIS_OPERAND_TYPE_REGISTER ? o->reg.value : ZYDIS_REGISTER_NONE;
    }
    bool is_memory(size_t n) const {
        const ZydisDecodedOperand* o = visible(n);
        return o && o->type == ZYDIS_OPERAND_TYPE_MEMORY;
    }
    // The memory operand among the explicit ones.
    const ZydisDecodedOperand* memory() const {
        if (!ok()) return nullptr;
        for (size_t n = 0; n < i.operand_count_visible; ++n)
            if (op[n].type == ZYDIS_OPERAND_TYPE_MEMORY) return &op[n];
        return nullptr;
    }
    // Its base is RIP (or EIP).
    bool ip_rel() const {
        const ZydisDecodedOperand* m = memory();
        return m && (m->mem.base == ZYDIS_REGISTER_RIP || m->mem.base == ZYDIS_REGISTER_EIP);
    }
    // The address a RIP-relative operand forms.
    uint64_t ip_rel_address() const {
        const ZydisDecodedOperand* m = memory();
        const uint64_t to = next() + uint64_t(m->mem.disp.value);
        return m->mem.base == ZYDIS_REGISTER_EIP ? uint32_t(to) : to;
    }
    // The displacement field: its offset in the instruction and its size in bytes.
    size_t disp_offset() const { return i.raw.disp.offset; }
    size_t disp_size() const { return ok() ? i.raw.disp.size / 8 : 0; }
    // The `n`th immediate as the instruction extends it.
    bool immediate(size_t n, uint64_t& value) const {
        size_t seen = 0;
        for (size_t k = 0; ok() && k < i.operand_count_visible; ++k)
            if (op[k].type == ZYDIS_OPERAND_TYPE_IMMEDIATE && seen++ == n) {
                value = op[k].imm.value.u;
                return true;
            }
        return false;
    }
    // The raw bytes of the `n`th immediate field.
    uint8_t imm8(size_t n) const { return uint8_t(i.raw.imm[n].value.u); }
    // A relative branch's or call's target (0 for any other).
    uint64_t near_target() const {
        for (size_t k = 0; ok() && k < i.operand_count_visible; ++k)
            if (op[k].type == ZYDIS_OPERAND_TYPE_IMMEDIATE && op[k].imm.is_relative)
                return next() + uint64_t(op[k].imm.value.s);
        return 0;
    }
    // The opcode byte and its map.
    bool opcode(ZydisOpcodeMap map, uint8_t value) const {
        return ok() && i.opcode_map == map && i.opcode == value;
    }
};

// Decodes the instruction at `bytes` (`len` of them), whose address is `ip`.
inline Insn decode(const uint8_t* bytes, size_t len, uint64_t ip) {
    ZydisDecoder decoder;
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64);
    Insn insn;
    insn.ip = ip;
    // No bytes at all: ended before the instruction, as the old decoder said
    // (Zydis takes an empty buffer for a bad argument).
    if (len == 0) return insn;
    insn.status =ZydisDecoderDecodeFull(&decoder, bytes, len, &insn.i, insn.op);
    return insn;
}

// How control leaves an instruction.
enum class Flow { Next, Branch, IndirectBranch, ConditionalBranch, Return, Call, IndirectCall, Interrupt, Xbegin, Exception };

inline bool relative(const Insn& insn) {
    for (size_t k = 0; k < insn.i.operand_count_visible; ++k)
        if (insn.op[k].type == ZYDIS_OPERAND_TYPE_IMMEDIATE && insn.op[k].imm.is_relative) return true;
    return false;
}

inline Flow flow(const Insn& insn) {
    if (!insn.ok()) return Flow::Exception;
    switch (insn.i.mnemonic) {
        case ZYDIS_MNEMONIC_JMP:
            return relative(insn) || insn.op[0].type == ZYDIS_OPERAND_TYPE_POINTER ? Flow::Branch : Flow::IndirectBranch;
        case ZYDIS_MNEMONIC_LOOP: case ZYDIS_MNEMONIC_LOOPE: case ZYDIS_MNEMONIC_LOOPNE:
        case ZYDIS_MNEMONIC_JRCXZ: case ZYDIS_MNEMONIC_JECXZ: case ZYDIS_MNEMONIC_JCXZ:
        case ZYDIS_MNEMONIC_JKZD: case ZYDIS_MNEMONIC_JKNZD:
            return Flow::ConditionalBranch;
        case ZYDIS_MNEMONIC_RET: case ZYDIS_MNEMONIC_IRET: case ZYDIS_MNEMONIC_IRETD: case ZYDIS_MNEMONIC_IRETQ:
        case ZYDIS_MNEMONIC_SYSRET: case ZYDIS_MNEMONIC_SYSEXIT: case ZYDIS_MNEMONIC_RSM: case ZYDIS_MNEMONIC_SKINIT:
        case ZYDIS_MNEMONIC_UIRET:
            return Flow::Return;
        case ZYDIS_MNEMONIC_CALL:
            return relative(insn) || insn.op[0].type == ZYDIS_OPERAND_TYPE_POINTER ? Flow::Call : Flow::IndirectCall;
        case ZYDIS_MNEMONIC_SYSCALL: case ZYDIS_MNEMONIC_SYSENTER: case ZYDIS_MNEMONIC_VMLAUNCH:
        case ZYDIS_MNEMONIC_VMRESUME: case ZYDIS_MNEMONIC_VMCALL: case ZYDIS_MNEMONIC_VMMCALL: case ZYDIS_MNEMONIC_VMRUN:
        case ZYDIS_MNEMONIC_TDCALL: case ZYDIS_MNEMONIC_SEAMCALL: case ZYDIS_MNEMONIC_SEAMRET:
            return Flow::Call;
        case ZYDIS_MNEMONIC_INT: case ZYDIS_MNEMONIC_INT3: case ZYDIS_MNEMONIC_INT1: case ZYDIS_MNEMONIC_INTO:
            return Flow::Interrupt;
        case ZYDIS_MNEMONIC_XBEGIN:
            return Flow::Xbegin;
        case ZYDIS_MNEMONIC_UD0: case ZYDIS_MNEMONIC_UD1: case ZYDIS_MNEMONIC_UD2:
            return Flow::Exception;
        default:
            return insn.i.meta.category == ZYDIS_CATEGORY_COND_BR ? Flow::ConditionalBranch : Flow::Next;
    }
}

// A 64-bit general register's number in the encoding (RAX 0 to R15 15), or -1.
inline int gpr_number(ZydisRegister r) {
    return ZydisRegisterGetClass(r) == ZYDIS_REGCLASS_GPR64 ? ZydisRegisterGetId(r) : -1;
}

// An XMM register's number, for the 16 a context holds, or -1.
inline int xmm_number(ZydisRegister r) {
    if (ZydisRegisterGetClass(r) != ZYDIS_REGCLASS_XMM) return -1;
    const int n = ZydisRegisterGetId(r);
    return n < 16 ? n : -1;
}

}  // namespace vicious::loader
