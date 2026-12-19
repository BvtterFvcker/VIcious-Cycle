// Operand fields of GFX10 instructions, by encoding (AMD's RDNA ISA layouts).
// A register range carries its size in dwords, read from the opcode's name
// and, for lane masks (VCC, EXEC, compare results), from the wave size.
#include <algorithm>
#include <bit>
#include <initializer_list>

#include "shader/gfx10/isa.h"

namespace vicious::shader::gfx10 {
namespace {

Operand none() { return Operand{}; }

Operand scalar(uint8_t code, uint8_t dwords) {
    return Operand{VICIOUS_GFX10_OP_SCALAR, code, dwords, 0, 0};
}

Operand vector(uint32_t reg, uint8_t dwords) {
    return Operand{VICIOUS_GFX10_OP_VECTOR, static_cast<uint8_t>(reg), dwords, 0, 0};
}

Operand constant(uint8_t code) { return Operand{VICIOUS_GFX10_OP_CONST, code, 0, 0, 0}; }

Operand literal(uint32_t value) { return Operand{VICIOUS_GFX10_OP_LITERAL, 0, 0, 0, value}; }

Operand attribute(uint8_t index, uint8_t chan, bool high) {
    return Operand{VICIOUS_GFX10_OP_ATTR, index, chan, static_cast<uint8_t>(high ? 1 : 0), 0};
}

// A 9-bit source field (the 8-bit scalar fields use the same codes below 256).
Operand source(uint32_t code, uint8_t dwords, uint32_t lit) {
    if (code <= 127) return scalar(static_cast<uint8_t>(code), dwords);
    if (code == 255) return literal(lit);
    if (code >= 256) return vector(code - 256, dwords);
    return constant(static_cast<uint8_t>(code));
}

void push(Fields& f, const Operand& op) {
    if (f.list_len < VICIOUS_GFX10_LIST) f.list[f.list_len++] = op;
}

bool is_one_of(std::string_view name, std::initializer_list<std::string_view> names) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

bool has(std::string_view name, std::string_view part) { return name.find(part) != std::string_view::npos; }

// The '_'-separated tokens of an opcode name.
std::vector<std::string_view> tokens(std::string_view name) {
    std::vector<std::string_view> out;
    size_t start = 0;
    for (;;) {
        size_t cut = name.find('_', start);
        out.push_back(name.substr(start, cut == std::string_view::npos ? std::string_view::npos : cut - start));
        if (cut == std::string_view::npos) break;
        start = cut + 1;
    }
    return out;
}

// VOP3-only opcodes that take two sources (the rest take three).
constexpr std::string_view kVop3TwoSources[] = {
    "v_add_f64",          "v_mul_f64",          "v_min_f64",          "v_max_f64",
    "v_ldexp_f64",        "v_mul_lo_u32",       "v_mul_hi_u32",       "v_mul_lo_i32",
    "v_mul_hi_i32",       "v_trig_preop_f64",   "v_lshlrev_b64",      "v_lshrrev_b64",
    "v_ashrrev_i64",      "v_add_nc_u16",       "v_sub_nc_u16",       "v_mul_lo_u16",
    "v_lshrrev_b16",      "v_ashrrev_i16",      "v_max_u16",          "v_max_i16",
    "v_min_u16",          "v_min_i16",          "v_add_nc_i16",       "v_sub_nc_i16",
    "v_add_co_u32",       "v_sub_co_u32",       "v_subrev_co_u32",    "v_pack_b32_f16",
    "v_cvt_pknorm_i16_f16", "v_cvt_pknorm_u16_f16", "v_lshlrev_b16",  "v_interp_p1ll_f16",
    "v_readlane_b32",     "v_writelane_b32",    "v_ldexp_f32",        "v_bfm_b32",
    "v_bcnt_u32_b32",     "v_mbcnt_lo_u32_b32", "v_mbcnt_hi_u32_b32", "v_cvt_pknorm_i16_f32",
    "v_cvt_pknorm_u16_f32", "v_cvt_pk_u16_u32", "v_cvt_pk_i16_i32",   "v_sub_nc_i32",
    "v_add_nc_i32",
};

// VOP3 opcodes whose bits 14:8 hold a scalar destination instead of abs/opsel.
constexpr std::string_view kVop3b[] = {
    "v_add_co_u32",    "v_sub_co_u32",    "v_subrev_co_u32", "v_add_co_ci_u32",  "v_sub_co_ci_u32",
    "v_subrev_co_ci_u32", "v_div_scale_f32", "v_div_scale_f64", "v_mad_u64_u32", "v_mad_i64_i32",
};

template <size_t N>
bool listed(const std::string_view (&list)[N], std::string_view name) {
    return std::find(std::begin(list), std::end(list), name) != std::end(list);
}

// VALU destinations that are SGPRs.
Operand valu_dst(std::string_view name, uint32_t field, uint8_t dwords) {
    if (name == "v_readlane_b32" || name == "v_readfirstlane_b32") return scalar(static_cast<uint8_t>(field), 1);
    return vector(field, dwords);
}

// Dwords of a type suffix such as b64 or f32.
uint8_t type_dwords(std::string_view token) {
    return (token == "b64" || token == "u64" || token == "i64" || token == "f64") ? 2 : 1;
}

std::string_view last_token(std::string_view name) {
    size_t cut = name.rfind('_');
    return cut == std::string_view::npos ? name : name.substr(cut + 1);
}

struct SaluDwords {
    uint8_t dst, src0, src1;
};

// sdst, ssrc0, ssrc1 dwords of a scalar ALU opcode.
SaluDwords salu_dwords(std::string_view name) {
    if (is_one_of(name, {"s_lshl_b64", "s_lshr_b64", "s_ashr_i64", "s_bfe_u64", "s_bfe_i64", "s_bitcmp0_b64",
                         "s_bitcmp1_b64"})) {
        return {2, 2, 1};
    }
    if (is_one_of(name, {"s_bfm_b64", "s_bitset0_b64", "s_bitset1_b64", "s_bitreplicate_b64_b32"})) return {2, 1, 1};
    if (is_one_of(name, {"s_bcnt0_i32_b64", "s_bcnt1_i32_b64", "s_ff0_i32_b64", "s_ff1_i32_b64", "s_flbit_i32_b64",
                         "s_flbit_i32_i64"})) {
        return {1, 2, 2};
    }
    uint8_t n = type_dwords(last_token(name));
    return {n, n, n};
}

struct ValuDwords {
    uint8_t dst;
    uint8_t src[3];
};

// vdst, src0-2 dwords of a VALU opcode.
ValuDwords valu_dwords(std::string_view name) {
    if (is_one_of(name, {"v_lshlrev_b64", "v_lshrrev_b64", "v_ashrrev_i64"})) return {2, {1, 2, 2}};
    if (is_one_of(name, {"v_ldexp_f64", "v_trig_preop_f64", "v_cmp_class_f64", "v_cmpx_class_f64"})) {
        return {2, {2, 1, 2}};
    }
    if (is_one_of(name, {"v_mad_u64_u32", "v_mad_i64_i32"})) return {2, {1, 1, 2}};
    if (is_one_of(name, {"v_qsad_pk_u16_u8", "v_mqsad_pk_u16_u8"})) return {2, {2, 1, 2}};
    if (name == "v_mqsad_u32_u8") return {4, {2, 1, 4}};
    if (name == "v_frexp_exp_i32_f64") return {1, {2, 2, 2}};
    std::vector<std::string_view> parts = tokens(name);
    if (parts.size() == 4 && parts[1] == "cvt") {
        uint8_t s = type_dwords(parts[3]);
        return {type_dwords(parts[2]), {s, s, s}};
    }
    uint8_t n = type_dwords(parts.back());
    return {n, {n, n, n}};
}

// Dwords of loaded, stored or atomic data, from the opcode name.
uint8_t data_dwords(std::string_view name) {
    uint8_t n = 1;
    for (std::string_view t : tokens(name)) {
        if (is_one_of(t, {"dwordx2", "x2", "xy", "b64", "u64", "i64", "f64"})) {
            n = 2;
        } else if (is_one_of(t, {"dwordx3", "xyz", "b96"})) {
            n = 3;
        } else if (is_one_of(t, {"dwordx4", "xyzw", "b128"})) {
            n = 4;
        } else if (t == "dwordx8") {
            n = 8;
        } else if (t == "dwordx16") {
            n = 16;
        }
    }
    if (has(name, "cmpswap")) n = static_cast<uint8_t>(n * 2);
    if (has(name, "format_d16")) n = static_cast<uint8_t>((n + 1) / 2);
    return n;
}

// Address dwords of an image opcode: offset, bias, compare, derivatives,
// coordinates, then LOD/clamp/mip, packed in pairs with a16.
uint8_t image_addr_dwords(std::string_view name, uint8_t dim, bool a16) {
    // Coordinates and derivatives per direction for 1D 2D 3D CUBE 1D_ARRAY
    // 2D_ARRAY 2D_MSAA 2D_MSAA_ARRAY.
    static constexpr uint8_t kDims[8][2] = {{1, 1}, {2, 2}, {3, 3}, {3, 2}, {2, 1}, {3, 2}, {3, 2}, {4, 2}};
    uint8_t coords = kDims[dim & 7][0], grads = kDims[dim & 7][1];
    if (name == "image_bvh_intersect_ray") return a16 ? 8 : 11;
    if (name == "image_bvh64_intersect_ray") return a16 ? 9 : 12;
    if (name == "image_get_resinfo") return 1;
    unsigned whole = 0, derivs = 0, packed = coords;
    std::string_view rest;
    bool sampled = false;
    if (name.starts_with("image_sample")) {
        rest = name.substr(12);
        sampled = true;
    } else if (name.starts_with("image_gather4")) {
        rest = name.substr(13);
        sampled = true;
    }
    if (sampled) {
        for (std::string_view t : tokens(rest)) {
            if (t == "o" || t == "b" || t == "c") {
                whole += 1;
            } else if (t == "d" || t == "cd") {
                derivs = grads;
            } else if (t == "l" || t == "cl") {
                packed += 1;
            }
        }
    } else if (has(name, "_mip")) {
        packed += 1;
    }
    unsigned n = a16 ? whole + 2 * ((derivs + 1) / 2) + (packed + 1) / 2 : whole + 2 * derivs + packed;
    return static_cast<uint8_t>(n);
}

bool bit(uint32_t word, unsigned n) { return ((word >> n) & 1) != 0; }

void set_cache(Fields& f, bool glc, bool slc, bool dlc) {
    f.glc = glc;
    f.slc = slc;
    f.dlc = dlc;
}

void fill_valu(const View& inst, std::string_view name, uint8_t lanes, Fields& v) {
    v.form = VICIOUS_GFX10_F_VALU;
    // No operands: the console compiler stores a shader hash in their fields.
    if (name == "v_nop" || name == "v_pipeflush" || name == "v_clrexcp") return;
    uint32_t w0 = inst.word(0);
    ValuDwords n = valu_dwords(name);
    bool compare = inst.encoding == Encoding::Vopc || (inst.encoding == Encoding::Vop3 && inst.opcode < 0x100);
    bool vop3b = listed(kVop3b, name);
    bool carry_in = name.ends_with("_co_ci_u32") || name == "v_cndmask_b32";
    if (inst.encoding == Encoding::Vop1 || inst.encoding == Encoding::Vop2 || inst.encoding == Encoding::Vopc) {
        uint32_t ext = inst.word(1);
        uint32_t src0 = w0 & 0x1FF;
        uint32_t vsrc1 = 256 + ((w0 >> 9) & 0xFF);
        uint32_t src1 = vsrc1;
        if (src0 == 0xF9) {
            uint8_t dst_sel = static_cast<uint8_t>((ext >> 8) & 7);
            uint8_t dst_unused = static_cast<uint8_t>((ext >> 11) & 3);
            uint8_t sel0 = static_cast<uint8_t>((ext >> 16) & 7), sel1 = static_cast<uint8_t>((ext >> 24) & 7);
            uint8_t sext = static_cast<uint8_t>(((ext >> 19) & 1) | ((ext >> 26) & 2));
            // The s0/s1 bits pick an SGPR or constant instead of a VGPR.
            src0 = (ext & 0xFF) | (((ext >> 23) & 1) == 0 ? 256u : 0u);
            if ((ext >> 31) == 1) src1 = vsrc1 - 256;
            v.neg = static_cast<uint8_t>(((ext >> 20) & 1) | ((ext >> 27) & 2));
            v.abs = static_cast<uint8_t>(((ext >> 21) & 1) | ((ext >> 28) & 2));
            v.has_sdwa = 1;
            v.src_sel[0] = sel0;
            v.src_sel[1] = sel1;
            v.sext = sext;
            if (compare) {
                if (((ext >> 15) & 1) == 1) v.dst = scalar(static_cast<uint8_t>((ext >> 8) & 0x7F), lanes);
                v.dst_sel = 6;
                v.dst_unused = 0;
            } else {
                v.clamp = ((ext >> 13) & 1) == 1;
                v.omod = static_cast<uint8_t>((ext >> 14) & 3);
                v.dst_sel = dst_sel;
                v.dst_unused = dst_unused;
            }
        } else if (src0 == 0xFA) {
            src0 = 256 + (ext & 0xFF);
            v.neg = static_cast<uint8_t>(((ext >> 20) & 1) | ((ext >> 21) & 2));
            v.abs = static_cast<uint8_t>(((ext >> 21) & 1) | ((ext >> 22) & 2));
            v.dpp = VICIOUS_GFX10_DPP_ROW;
            v.dpp_ctrl = static_cast<uint16_t>((ext >> 8) & 0x1FF);
            v.row_mask = static_cast<uint8_t>(ext >> 28);
            v.bank_mask = static_cast<uint8_t>((ext >> 24) & 0xF);
            v.bound_ctrl = ((ext >> 19) & 1) == 1;
            v.fi = ((ext >> 18) & 1) == 1;
        } else if (src0 == 0xE9 || src0 == 0xEA) {
            v.dpp = VICIOUS_GFX10_DPP_LANES;
            v.dpp_sel = ext >> 8;
            v.fi = src0 == 0xEA;
            src0 = 256 + (ext & 0xFF);
        }
        Operand op0 = source(src0, n.src[0], ext);
        Operand op1 = source(src1, n.src[1], ext);
        if (inst.encoding == Encoding::Vopc) {
            uint8_t mask = name.starts_with("v_cmpx") ? kExec : kVcc;
            if (v.dst.kind == VICIOUS_GFX10_OP_NONE) v.dst = scalar(mask, lanes);
            push(v, op0);
            push(v, op1);
        } else if (inst.encoding == Encoding::Vop1) {
            v.dst = valu_dst(name, (w0 >> 17) & 0xFF, n.dst);
            push(v, op0);
        } else {
            v.dst = vector((w0 >> 17) & 0xFF, n.dst);
            if (name.ends_with("mk_f32") || name.ends_with("mk_f16")) {
                push(v, op0);
                push(v, literal(ext));
                push(v, op1);
            } else if (name.ends_with("ak_f32") || name.ends_with("ak_f16")) {
                push(v, op0);
                push(v, op1);
                push(v, literal(ext));
            } else {
                push(v, op0);
                push(v, op1);
            }
            if (carry_in) push(v, scalar(kVcc, lanes));
            if (name.ends_with("_co_ci_u32")) v.carry = scalar(kVcc, lanes);
        }
        return;
    }
    // VOP3 and VOP3P.
    uint32_t w1 = inst.word(1);
    auto field = [&](unsigned i) { return (w1 >> (9 * i)) & 0x1FF; };
    unsigned count;
    if (inst.encoding == Encoding::Vop3p) {
        count = (name.starts_with("v_pk_") && !has(name, "_fma_") && !has(name, "_mad_")) ? 2 : 3;
    } else if (inst.opcode < 0x100) {
        count = 2;
    } else if (inst.opcode < 0x140) {
        count = 2 + (carry_in ? 1 : 0);
    } else if (inst.opcode >= 0x180 && inst.opcode < 0x200) {
        count = 1;
    } else if (listed(kVop3TwoSources, name)) {
        count = 2;
    } else {
        count = 3;
    }
    for (unsigned i = 0; i < count; ++i) {
        uint32_t code = field(i);
        if (i == 0 && name.starts_with("v_interp_")) {
            push(v, attribute(static_cast<uint8_t>(code & 0x3F), static_cast<uint8_t>((code >> 6) & 3),
                              ((code >> 8) & 1) == 1));
        } else if (i == 2 && carry_in) {
            push(v, source(code, lanes, inst.word(2)));
        } else {
            push(v, source(code, n.src[i], inst.word(2)));
        }
    }
    v.clamp = ((w0 >> 15) & 1) == 1;
    v.neg = static_cast<uint8_t>(w1 >> 29);
    if (inst.encoding == Encoding::Vop3p) {
        v.neg_hi = static_cast<uint8_t>((w0 >> 8) & 7);
        v.opsel = static_cast<uint8_t>((w0 >> 11) & 7);
        v.opsel_hi = static_cast<uint8_t>(((w1 >> 27) & 3) | ((w0 >> 12) & 4));
    } else {
        v.omod = static_cast<uint8_t>((w1 >> 27) & 3);
        if (vop3b) {
            v.carry = scalar(static_cast<uint8_t>((w0 >> 8) & 0x7F), lanes);
        } else {
            v.abs = static_cast<uint8_t>((w0 >> 8) & 7);
            v.opsel = static_cast<uint8_t>((w0 >> 11) & 0xF);
        }
    }
    uint32_t vdst = w0 & 0xFF;
    // A v_cmpx in the VOP3 form writes EXEC; its SDST field is not where the result goes.
    if (name.starts_with("v_cmpx")) v.dst = scalar(kExec, lanes);
    else v.dst = compare ? scalar(static_cast<uint8_t>(vdst), lanes) : valu_dst(name, vdst, n.dst);
}

}  // namespace

bool ds_pair(std::string_view name) {
    for (std::string_view t : tokens(name)) {
        if (t.starts_with("read2") || t.starts_with("write2") || t.starts_with("wrxchg2")) return true;
    }
    return false;
}

namespace {

// The operand fields as the machine words give them.
Fields fields_raw(const View& inst, bool wave64) {
    Fields f{};
    std::string_view name = opcode_name(inst.encoding, inst.opcode);
    uint32_t w0 = inst.word(0), w1 = inst.word(1);
    switch (inst.encoding) {
        case Encoding::Sop2:
        case Encoding::Sop1:
        case Encoding::Sopc: {
            f.form = VICIOUS_GFX10_F_SOP;
            SaluDwords d = salu_dwords(name);
            Operand sdst = scalar(static_cast<uint8_t>((w0 >> 16) & 0x7F), d.dst);
            auto ssrc = [&](unsigned shift, uint8_t dwords) { return source((w0 >> shift) & 0xFF, dwords, w1); };
            if (inst.encoding == Encoding::Sop2) {
                f.dst = sdst;
                push(f, ssrc(0, d.src0));
                push(f, ssrc(8, d.src1));
            } else if (inst.encoding == Encoding::Sopc) {
                push(f, ssrc(0, d.src0));
                push(f, ssrc(8, d.src1));
            } else if (name == "s_getpc_b64") {
                f.dst = sdst;
            } else if (name == "s_setpc_b64" || name == "s_rfe_b64") {
                push(f, ssrc(0, d.src0));
            } else {
                f.dst = sdst;
                push(f, ssrc(0, d.src0));
            }
            break;
        }
        case Encoding::Sopk: {
            f.form = VICIOUS_GFX10_F_SOP;
            Operand sdst = scalar(static_cast<uint8_t>((w0 >> 16) & 0x7F), name == "s_call_b64" ? 2 : 1);
            if (name == "s_setreg_imm32_b32") {
                push(f, literal(w1));
            } else if (name == "s_version") {
            } else if (name.starts_with("s_cmpk_") || name.starts_with("s_waitcnt_") || name == "s_setreg_b32") {
                push(f, sdst);
            } else {
                f.dst = sdst;
            }
            f.has_imm = 1;
            f.imm = static_cast<uint16_t>(w0);
            break;
        }
        case Encoding::Sopp:
            f.form = VICIOUS_GFX10_F_SOPP;
            f.has_imm = 1;
            f.imm = static_cast<uint16_t>(w0);
            break;
        case Encoding::Smem: {
            f.form = VICIOUS_GFX10_F_SMEM;
            bool no_data = name == "s_gl1_inv" || name == "s_dcache_inv" || name == "s_dcache_wb" ||
                           name.starts_with("s_dcache_discard");
            if (!no_data) {
                uint8_t d = (name == "s_memtime" || name == "s_memrealtime") ? 2 : data_dwords(name);
                f.data = scalar(static_cast<uint8_t>((w0 >> 6) & 0x7F), d);
            }
            uint8_t base = static_cast<uint8_t>(2 + 2 * (name.starts_with("s_buffer_") ? 1 : 0));
            f.base = scalar(static_cast<uint8_t>((w0 & 0x3F) << 1), base);
            f.offset = static_cast<int32_t>(w1 << 11) >> 11;
            f.soffset = scalar(static_cast<uint8_t>(w1 >> 25), 1);
            set_cache(f, bit(w0, 16), false, bit(w0, 14));
            break;
        }
        case Encoding::Vop1:
        case Encoding::Vop2:
        case Encoding::Vopc:
        case Encoding::Vop3:
        case Encoding::Vop3p:
            fill_valu(inst, name, wave64 ? 2 : 1, f);
            break;
        case Encoding::Vintrp: {
            f.form = VICIOUS_GFX10_F_VINTRP;
            uint8_t vsrc = static_cast<uint8_t>(w0 & 0xFF);
            f.dst = vector(w0 >> 18, 1);
            f.src = name == "v_interp_mov_f32" ? constant(vsrc) : vector(vsrc, 1);
            f.attr = attribute(static_cast<uint8_t>((w0 >> 10) & 0x3F), static_cast<uint8_t>((w0 >> 8) & 3), false);
            break;
        }
        case Encoding::Ds: {
            f.form = VICIOUS_GFX10_F_DS;
            uint8_t ty = data_dwords(name);
            bool pair = ds_pair(name);
            bool returns = has(name, "read") || has(name, "_rtn") ||
                           is_one_of(name, {"ds_swizzle_b32", "ds_permute_b32", "ds_bpermute_b32", "ds_append",
                                            "ds_consume", "ds_ordered_count"});
            bool no_addr = name.starts_with("ds_gws") || has(name, "addtid") ||
                           is_one_of(name, {"ds_nop", "ds_append", "ds_consume"});
            unsigned data;
            if (has(name, "read") || has(name, "src2") ||
                is_one_of(name, {"ds_swizzle_b32", "ds_nop", "ds_append", "ds_consume", "ds_ordered_count",
                                 "ds_gws_sema_v", "ds_gws_sema_p", "ds_gws_sema_release_all"})) {
                data = 0;
            } else if (pair || has(name, "cmpst") || has(name, "mskor")) {
                data = 2;
            } else {
                data = 1;
            }
            if (returns) f.dst = vector(w1 >> 24, static_cast<uint8_t>(ty * (1 + (pair ? 1 : 0))));
            if (!no_addr) f.addr = vector(w1 & 0xFF, 1);
            for (unsigned i = 0; i < data; ++i) push(f, vector((w1 >> (8 + 8 * i)) & 0xFF, ty));
            f.offset0 = static_cast<uint8_t>(w0);
            f.offset1 = static_cast<uint8_t>(w0 >> 8);
            f.gds = bit(w0, 17);
            break;
        }
        case Encoding::Mubuf:
        case Encoding::Mtbuf: {
            f.form = VICIOUS_GFX10_F_BUFFER;
            bool offen = bit(w0, 12), idxen = bit(w0, 13), tfe = bit(w1, 23);
            bool mtbuf = inst.encoding == Encoding::Mtbuf;
            if (!name.ends_with("_inv")) {
                f.data = vector((w1 >> 8) & 0xFF, static_cast<uint8_t>(data_dwords(name) + (tfe ? 1 : 0)));
            }
            f.addr = vector(w1 & 0xFF, static_cast<uint8_t>(1 + ((offen && idxen) ? 1 : 0)));
            f.rsrc = scalar(static_cast<uint8_t>(((w1 >> 16) & 0x1F) << 2), 4);
            f.soffset = source(w1 >> 24, 1, 0);
            f.offset = static_cast<int32_t>(w0 & 0xFFF);
            f.offen = offen;
            f.idxen = idxen;
            if (mtbuf) {
                f.has_format = 1;
                f.format = static_cast<uint8_t>((w0 >> 19) & 0x7F);
            }
            f.lds = !mtbuf && bit(w0, 16);
            f.tfe = tfe;
            set_cache(f, bit(w0, 14), bit(w1, 22), bit(w0, 15));
            break;
        }
        case Encoding::Mimg: {
            f.form = VICIOUS_GFX10_F_IMAGE;
            uint8_t dim = static_cast<uint8_t>((w0 >> 3) & 7), dmask = static_cast<uint8_t>((w0 >> 8) & 0xF);
            bool a16 = bit(w1, 30), d16 = bit(w1, 31);
            bool r128 = bit(w0, 15), tfe = bit(w0, 16), lwe = bit(w0, 17);
            unsigned data = name.starts_with("image_gather4") ? 4 : std::max(std::popcount(unsigned{dmask}), 1);
            if (d16) data = (data + 1) / 2;
            uint8_t count = image_addr_dwords(name, dim, a16);
            if (((w0 >> 1) & 3) == 0) {
                push(f, vector(w1 & 0xFF, count));
            } else {
                // NSA: one VGPR per address, the first in dword 1, the rest in
                // the extra dwords.
                for (unsigned i = 0; i < count; ++i) {
                    if (i == 0) {
                        push(f, vector(w1 & 0xFF, 1));
                    } else {
                        push(f, vector((inst.word(2 + (i - 1) / 4) >> (8 * ((i - 1) % 4))) & 0xFF, 1));
                    }
                }
            }
            bool sampled =
                name.starts_with("image_sample") || name.starts_with("image_gather4") || name.starts_with("image_get_lod");
            f.data = vector((w1 >> 8) & 0xFF, static_cast<uint8_t>(data + ((tfe || lwe) ? 1 : 0)));
            f.rsrc = scalar(static_cast<uint8_t>(((w1 >> 16) & 0x1F) << 2), r128 ? 4 : 8);
            if (sampled) f.sampler = scalar(static_cast<uint8_t>(((w1 >> 21) & 0x1F) << 2), 4);
            f.dmask = dmask;
            f.dim = dim;
            f.unorm = bit(w0, 12);
            f.r128 = r128;
            f.a16 = a16;
            f.d16 = d16;
            f.tfe = tfe;
            f.lwe = lwe;
            set_cache(f, bit(w0, 13), bit(w0, 25), bit(w0, 7));
            break;
        }
        case Encoding::Flat:
        case Encoding::Global:
        case Encoding::Scratch: {
            f.form = VICIOUS_GFX10_F_FLAT;
            uint8_t saddr = static_cast<uint8_t>((w1 >> 16) & 0x7F);
            bool glc = bit(w0, 16);
            uint8_t n = data_dwords(name);
            bool load = has(name, "_load_"), atomic = has(name, "_atomic_");
            if (inst.encoding == Encoding::Flat) {
                f.addr = vector(w1 & 0xFF, 2);
            } else if (inst.encoding == Encoding::Global) {
                f.addr = vector(w1 & 0xFF, static_cast<uint8_t>(1 + (saddr == kNull ? 1 : 0)));
            } else if (saddr == kNull) {
                // With an SGPR base, scratch takes no VGPR.
                f.addr = vector(w1 & 0xFF, 1);
            }
            uint8_t ret = (atomic && has(name, "cmpswap")) ? static_cast<uint8_t>(n / 2) : n;
            if (load || (atomic && glc)) f.dst = vector(w1 >> 24, ret);
            if (!load) f.data = vector((w1 >> 8) & 0xFF, n);
            if (inst.encoding != Encoding::Flat) {
                f.saddr = scalar(saddr, static_cast<uint8_t>(1 + (inst.encoding == Encoding::Global ? 1 : 0)));
            }
            f.offset = inst.encoding == Encoding::Flat ? static_cast<int16_t>(w0 & 0x7FF)
                                                       : static_cast<int16_t>(static_cast<int16_t>(w0 << 4) >> 4);
            f.lds = bit(w0, 13);
            set_cache(f, glc, bit(w0, 17), bit(w0, 12));
            break;
        }
        case Encoding::Exp: {
            f.form = VICIOUS_GFX10_F_EXP;
            bool compr = bit(w0, 10);
            f.target = static_cast<uint8_t>((w0 >> 4) & 0x3F);
            for (unsigned i = 0; i < 4; ++i) {
                unsigned slot = compr ? i / 2 : i;
                push(f, bit(w0, i) ? vector((w1 >> (8 * slot)) & 0xFF, 1) : none());
            }
            f.compr = compr;
            f.done = bit(w0, 11);
            f.vm = bit(w0, 12);
            break;
        }
    }
    return f;
}

// Adds `by` to a VGPR operand's number. A rewritten program keeps both
// copies of its VGPRs within 0-255 (shader/twin), so the number fits the
// operand's byte.
void move_vgpr(Operand& op, uint16_t by) {
    if (op.kind == VICIOUS_GFX10_OP_VECTOR) op.a = static_cast<uint8_t>(op.a + by);
}

// The VGPR bases: the destinations moved by `dst`, the other operands by
// `src`. A buffer's or an image's data operand counts as a destination, a
// store's too.
void move_vgprs(Fields& f, uint16_t dst, uint16_t src) {
    const auto list = [&](uint16_t by) {
        for (uint32_t i = 0; i < f.list_len && i < VICIOUS_GFX10_LIST; ++i) move_vgpr(f.list[i], by);
    };
    switch (f.form) {
        case VICIOUS_GFX10_F_VALU:
            move_vgpr(f.dst, dst);
            list(src);
            break;
        case VICIOUS_GFX10_F_VINTRP:
            move_vgpr(f.dst, dst);
            move_vgpr(f.src, src);
            break;
        case VICIOUS_GFX10_F_DS:
            move_vgpr(f.dst, dst);
            move_vgpr(f.addr, src);
            list(src);
            break;
        case VICIOUS_GFX10_F_BUFFER:
            move_vgpr(f.data, dst);
            move_vgpr(f.addr, src);
            move_vgpr(f.rsrc, src);
            move_vgpr(f.soffset, src);
            break;
        case VICIOUS_GFX10_F_IMAGE:
            move_vgpr(f.data, dst);
            list(src);
            move_vgpr(f.rsrc, src);
            move_vgpr(f.sampler, src);
            break;
        case VICIOUS_GFX10_F_FLAT:
            move_vgpr(f.dst, dst);
            move_vgpr(f.addr, src);
            move_vgpr(f.data, src);
            move_vgpr(f.saddr, src);
            break;
        case VICIOUS_GFX10_F_EXP:
        case VICIOUS_GFX10_F_SOP:
            list(src);
            break;
        case VICIOUS_GFX10_F_SMEM:
            move_vgpr(f.base, src);
            move_vgpr(f.soffset, src);
            break;
        default:
            break;
    }
}

}  // namespace

Fields fields(const View& inst, bool wave64) {
    Fields f = fields_raw(inst, wave64);
    if (inst.vgpr_base_dst != 0 || inst.vgpr_base_src != 0) move_vgprs(f, inst.vgpr_base_dst, inst.vgpr_base_src);
    return f;
}

}  // namespace vicious::shader::gfx10
