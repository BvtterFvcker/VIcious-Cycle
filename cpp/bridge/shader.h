/* The GFX10 machine-code decoder (cpp/shader/gfx10) in plain C: instruction
   boundaries, operand fields, SP3 text, for test_shader. Nothing thrown
   crosses it. The translator's own interface: bridge/translator.h. */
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

/* A decoder refusal: the byte offset and a static message. */
typedef struct {
    size_t offset;
    const char* reason;
    size_t reason_len;
} vicious_gfx10_error_t;

/* One instruction as its owner holds it. */
typedef struct {
    size_t offset;
    const uint32_t* words;
    size_t word_count;
    uint16_t opcode;
    uint8_t encoding;
} vicious_gfx10_view_t;

/* One decoded instruction; its words start at `first_word` of the words out. */
typedef struct {
    size_t offset;
    size_t first_word;
    uint32_t word_count;
    uint16_t opcode;
    uint8_t encoding;
} vicious_gfx10_found_t;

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

/* Flow kinds after an instruction. */
enum { VICIOUS_GFX10_NEXT = 0, VICIOUS_GFX10_STOP, VICIOUS_GFX10_JUMP, VICIOUS_GFX10_BRANCH };

/* AMD's name for an opcode, or NULL; its length in *len. */
const char* vicious_shader_gfx10_name(uint8_t encoding, uint16_t opcode, size_t* len);

/* Every instruction reachable from offset 0, sorted by offset. `list` and
   `words` hold len / 4 entries each. 0: done, *count set; 1: refused, *error
   set. */
int32_t vicious_shader_gfx10_decode(const uint8_t* code, size_t len, vicious_gfx10_found_t* list,
                                    uint32_t* words, size_t* count, vicious_gfx10_error_t* error);

/* Where execution goes after chain[0]. chain[1..] are the instructions
   before it, each the one with the highest offset below the last (as many as
   the owner has, up to four). 0: *kind and *target set; 1: *error set. */
int32_t vicious_shader_gfx10_control(const vicious_gfx10_view_t* chain, size_t chain_len,
                                     size_t code_len, uint32_t* kind, size_t* target,
                                     vicious_gfx10_error_t* error);

/* The operand fields; `wave64` sizes lane masks. */
void vicious_shader_gfx10_fields(const vicious_gfx10_view_t* inst, int32_t wave64,
                                 vicious_gfx10_fields_t* out);

/* The instruction in SP3 syntax. Writes up to `room` bytes (no terminator)
   and returns the whole length. */
size_t vicious_shader_gfx10_text(const vicious_gfx10_view_t* inst, int32_t wave64, char* out,
                                 size_t room);

/* An operand in SP3 syntax, as above. */
size_t vicious_shader_gfx10_operand_text(const vicious_gfx10_operand_t* op, char* out,
                                         size_t room);

#ifdef __cplusplus
}
#endif
