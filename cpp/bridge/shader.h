/* The types of the GFX10 machine-code decoder (cpp/shader/gfx10/isa.h):
   encodings, operands and an instruction's fields. The translator's
   interface: bridge/translator.h. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- GFX10 machine code (shader/gfx10) ------------------------------------------- */

/* Encodings, in this order: SOP2 SOPK SOP1 SOPC SOPP SMEM VOP2 VOP1 VOPC VOP3
   VOP3P VINTRP DS MUBUF MTBUF MIMG EXP FLAT GLOBAL SCRATCH. */
enum {
    VICIOUS_GFX10_SOP2 = 0,
    VICIOUS_GFX10_SOPK,
    VICIOUS_GFX10_SOP1,
    VICIOUS_GFX10_SOPC,
    VICIOUS_GFX10_SOPP,
    VICIOUS_GFX10_SMEM,
    VICIOUS_GFX10_VOP2,
    VICIOUS_GFX10_VOP1,
    VICIOUS_GFX10_VOPC,
    VICIOUS_GFX10_VOP3,
    VICIOUS_GFX10_VOP3P,
    VICIOUS_GFX10_VINTRP,
    VICIOUS_GFX10_DS,
    VICIOUS_GFX10_MUBUF,
    VICIOUS_GFX10_MTBUF,
    VICIOUS_GFX10_MIMG,
    VICIOUS_GFX10_EXP,
    VICIOUS_GFX10_FLAT,
    VICIOUS_GFX10_GLOBAL,
    VICIOUS_GFX10_SCRATCH,
};

/* Operand kinds. SCALAR: a = code, b = dwords. VECTOR: a = register,
   b = dwords. CONST: a = code. LITERAL: value. ATTR: a = index, b = channel,
   high = upper f16 half. NONE: absent. */
enum {
    VICIOUS_GFX10_OP_NONE = 0,
    VICIOUS_GFX10_OP_SCALAR,
    VICIOUS_GFX10_OP_VECTOR,
    VICIOUS_GFX10_OP_CONST,
    VICIOUS_GFX10_OP_LITERAL,
    VICIOUS_GFX10_OP_ATTR,
};

typedef struct {
    uint8_t kind;
    uint8_t a;
    uint8_t b;
    uint8_t high;
    uint32_t value;
} vicious_gfx10_operand_t;

/* Field forms. */
enum {
    VICIOUS_GFX10_F_SOP = 0, /* dst, list = sources, has_imm/imm (SOPK) */
    VICIOUS_GFX10_F_SOPP,    /* imm */
    VICIOUS_GFX10_F_SMEM,    /* data, base, offset, soffset, cache */
    VICIOUS_GFX10_F_VALU,    /* dst, carry, list = sources, modifiers, sdwa, dpp */
    VICIOUS_GFX10_F_VINTRP,  /* dst, src, attr */
    VICIOUS_GFX10_F_DS,      /* dst, addr, list = data, offset0/1, gds */
    VICIOUS_GFX10_F_BUFFER,  /* data, addr, rsrc, soffset, offset, offen, idxen, format, lds, tfe, cache */
    VICIOUS_GFX10_F_IMAGE,   /* data, list = addresses, rsrc, sampler, dmask, dim, flags, cache */
    VICIOUS_GFX10_F_FLAT,    /* dst, addr, data, saddr, offset, lds, cache */
    VICIOUS_GFX10_F_EXP,     /* target, list = the four channels (NONE: off), compr, done, vm */
};

enum { VICIOUS_GFX10_LIST = 16 };
enum { VICIOUS_GFX10_DPP_NONE = 0, VICIOUS_GFX10_DPP_ROW = 1, VICIOUS_GFX10_DPP_LANES = 2 };

typedef struct {
    uint8_t form;
    vicious_gfx10_operand_t dst, carry, data, addr, base, rsrc, soffset, sampler, saddr, src, attr;
    vicious_gfx10_operand_t list[VICIOUS_GFX10_LIST];
    uint32_t list_len;
    uint8_t has_imm;
    uint16_t imm;
    int32_t offset;
    uint8_t offset0, offset1;
    uint8_t gds, offen, idxen, lds, tfe;
    uint8_t has_format, format;
    uint8_t dmask, dim, unorm, r128, a16, d16, lwe;
    uint8_t glc, slc, dlc;
    uint8_t target, compr, done, vm;
    /* VALU modifiers: bit i applies to source i. */
    uint8_t neg, abs, neg_hi, opsel, opsel_hi, omod, clamp;
    uint8_t has_sdwa, dst_sel, dst_unused, src_sel[2], sext;
    uint8_t dpp; /* VICIOUS_GFX10_DPP_* */
    uint16_t dpp_ctrl;
    uint8_t row_mask, bank_mask, bound_ctrl, fi;
    uint32_t dpp_sel;
} vicious_gfx10_fields_t;

#ifdef __cplusplus
}
#endif
