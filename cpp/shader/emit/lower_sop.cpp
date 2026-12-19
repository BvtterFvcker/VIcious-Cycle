// The lowering's scalar ALU instructions, group meetings and the lane count
// test (see lower.h).
#include <algorithm>
#include <string_view>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;

void Lower::lds_meeting() {
    meets.push_back(cur_ir);
    const V mode = s.m.i32(MEETING_MODE);
    const Ty void_ = s.t.void_;
    s.op(cur, "barrier", Attr::NoDuplicate, void_, 80, {mode});
}

bool Lower::dead(Value v, std::vector<Value>& seen) const {
    if (stale.contains(v)) return true;
    if (mask_data != MaskData::Console && ix.is_mask(v)) return true;
    const auto it = phi_at.find(v);
    if (it == phi_at.end()) return false;
    if (std::find(seen.begin(), seen.end(), v) != seen.end()) return true;
    seen.push_back(v);
    const auto [b, i] = it->second;
    for (Value a : x.p.blocks[b].phis[i].args)
        if (!dead(a, seen)) return false;
    return true;
}

bool Lower::uniform_test(const ir::Inst& in) const {
    const Program& p = x.p;
    auto writer = [&](std::optional<Value> v) -> const ir::Inst* {
        if (!v) return nullptr;
        const auto d = def_block.find(*v);
        if (d == def_block.end()) return nullptr;
        for (const auto& i : p.blocks[d->second].insts)
            for (const auto& w : i.writes)
                if (w.second == *v) return &i;
        return nullptr;
    };
    auto scalar_of = [](const ir::Inst& i, const Operand& op) -> std::optional<Value> {
        if (is_scalar(op) && op.a != NULL_ && op.a != EXEC) return read_of(i, ir::S(op.a));
        return std::nullopt;
    };
    if (!ir::starts(in.name, "s_bcnt1_i32_")) return false;
    if (in.fields.form != VICIOUS_GFX10_F_SOP || in.fields.list_len == 0) return false;
    const ir::Inst* xr = nullptr;
    if (const auto v = scalar_of(in, in.fields.list[0])) xr = writer(v);
    if (!xr) return false;
    const auto& xf = xr->fields;
    if (xf.form != VICIOUS_GFX10_F_SOP) return false;
    bool exec = false;
    for (uint32_t k = 0; k < xf.list_len; ++k) exec |= is_scalar(xf.list[k]) && xf.list[k].a == EXEC;
    if (!(xr->name == "s_xor_b64" || xr->name == "s_xor_b32") || !exec) return false;
    const ir::Inst* cmp = nullptr;
    for (uint32_t k = 0; k < xf.list_len; ++k)
        if (const auto v = scalar_of(*xr, xf.list[k])) {
            cmp = writer(v);
            break;
        }
    if (!cmp) return false;
    const auto& f = cmp->fields;
    if (f.form != VICIOUS_GFX10_F_VALU) return false;
    if (!(cmp->name == "v_cmp_eq_u32" || cmp->name == "v_cmp_eq_i32") || f.has_sdwa || f.dpp != VICIOUS_GFX10_DPP_NONE)
        return false;
    std::optional<Value> lanes;
    for (uint32_t k = 0; k < f.list_len && !lanes; ++k)
        if (is_vector(f.list[k])) lanes = read_of(*cmp, ir::V(f.list[k].a));
    const ir::Inst* first = nullptr;
    for (uint32_t k = 0; k < f.list_len; ++k)
        if (const auto v = scalar_of(*cmp, f.list[k])) {
            first = writer(v);
            break;
        }
    if (!lanes || !first) return false;
    if (first->name != "v_readfirstlane_b32") return false;
    const auto& g = first->fields;
    if (g.form != VICIOUS_GFX10_F_VALU || g.list_len == 0 || !is_vector(g.list[0])) return false;
    return read_of(*first, ir::V(g.list[0].a)) == lanes;
}

bool Lower::is_mask_value(std::optional<Value> v) const { return v && ix.masks.contains(*v); }

void Lower::sop(const ir::Inst& in) {
    const auto& f = in.fields;
    const std::string_view name = in.name;
    const Why name_why = in.name.data();
    const auto scc = write_of(in, ir::kScc);
    std::optional<uint8_t> dst_code;
    if (is_scalar(f.dst)) dst_code = f.dst.a;
    std::optional<Value> lo;
    if (dst_code) lo = write_of(in, ir::S(*dst_code));
    if (write_of(in, ir::S(EXEC)) || is_mask_value(lo)) throw Refused{LANE_MASK};
    if (name == "s_setreg_imm32_b32" || name == "s_setreg_b32" || name == "s_swappc_b64" || name == "s_version" ||
        ir::starts(name, "s_waitcnt"))
        throw Refused{"a register the emitter does not model"};
    if (name == "s_getpc_b64") {
        const V z = s.m.i32(0);
        const V at = s.m.i32(uint32_t(in.machine.offset) + 4);
        std::optional<Value> hi;
        if (dst_code) hi = write_of(in, ir::S(*dst_code + 1));
        set(lo, Val::i32(at));
        set(hi, Val::i32(z));
        return;
    }
    const size_t c = cur;
    const uint16_t imm = f.has_imm ? f.imm : 0;
    auto src32 = [&](size_t k) -> V {
        if (k == 0 && (name == "s_addk_i32" || name == "s_mulk_i32")) {
            if (!ir::present(f.dst)) throw Refused{"a missing operand"};
            return operand(in, f.dst);
        }
        if (k >= f.list_len) throw Refused{"a missing operand"};
        return operand(in, f.list[k]);
    };
    auto sext16 = [&]() { return s.m.i32(uint32_t(int32_t(int16_t(imm)))); };
    auto half = [&](size_t k, uint8_t h) -> V {
        if (k < f.list_len) {
            const Operand& op = f.list[k];
            if (is_scalar(op) && op.a != NULL_) {
                const auto v = read_of(in, ir::S(op.a + h));
                if (!v) throw Refused{"an unread operand"};
                return i32_of(*v);
            }
            if (h == 0) return operand(in, op);
            if (is_const(op)) {
                const auto xv = resource::inline_constant(op.a);
                if (!xv) throw Refused{"a special operand"};
                return s.m.i32(int32_t(*xv) < 0 ? UINT32_MAX : 0);
            }
        }
        return s.m.i32(0);
    };
    if (ir::starts(name, "s_bitcmp")) {
        const std::string_view op = name.substr(8);
        const V bit = src32(1);
        const V k31 = s.m.i32(31);
        const V idx = s.m.bin(c, Bin::And, bit, k31);
        V word;
        if (ir::ends(op, "_b64")) {
            const V a = half(0, 0);
            const V b = half(0, 1);
            const V k32 = s.m.i32(32);
            V upper = s.m.bin(c, Bin::And, bit, k32);
            const V z = s.m.i32(0);
            upper = s.m.cmp(c, pred::NE, upper, z);
            word = s.m.select(c, upper, b, a);
        } else {
            word = src32(0);
        }
        const V shifted = s.m.bin(c, Bin::LShr, word, idx);
        const V one = s.m.i32(1);
        const V tested = s.m.bin(c, Bin::And, shifted, one);
        const V want = s.m.i32(ir::starts(op, "1") ? 1 : 0);
        const V r = s.m.cmp(c, pred::EQ, tested, want);
        set(scc, Val::bit(r));
        return;
    }
    if (ir::starts(name, "s_cmp_") && ir::ends(name, "_u64")) {
        const std::string_view op = name.substr(6);
        std::optional<V> r;
        for (uint8_t h = 0; h < 2; ++h) {
            const V a = half(0, h);
            const V b = half(1, h);
            const V e = s.m.cmp(c, pred::EQ, a, b);
            r = r ? s.m.bin(c, Bin::And, *r, e) : e;
        }
        if (ir::starts(op, "lg")) {
            const V t = s.m.bool_(true);
            r = s.m.bin(c, Bin::Xor, *r, t);
        }
        set(scc, Val::bit(*r));
        return;
    }
    if (ir::starts(name, "s_cmp_") || ir::starts(name, "s_cmpk_")) {
        const bool k_form = ir::starts(name, "s_cmpk_");
        const std::string_view op = name.substr(k_form ? 7 : 6);
        V a, b;
        if (k_form) {
            b = ir::ends(op, "_i32") ? sext16() : s.m.i32(uint32_t(imm));
            a = src32(0);
        } else {
            if (ir::ends(op, "64")) throw Refused{"a 64-bit scalar compare"};
            a = src32(0);
            b = src32(1);
        }
        const bool is_signed = ir::ends(op, "_i32");
        const std::string_view two = op.substr(0, 2);
        uint8_t p;
        if (two == "eq") p = pred::EQ;
        else if (two == "lg") p = pred::NE;
        else if (two == "gt") p = is_signed ? pred::SGT : pred::IUGT;
        else if (two == "ge") p = is_signed ? pred::SGE : pred::IUGE;
        else if (two == "lt") p = is_signed ? pred::SLT : pred::IULT;
        else if (two == "le") p = is_signed ? pred::SLE : pred::IULE;
        else throw Refused{"a scalar compare"};
        const V r = s.m.cmp(c, p, a, b);
        set(scc, Val::bit(r));
        return;
    }
    const bool wide = ir::ends(name, "_b64") || ir::ends(name, "_u64") || ir::ends(name, "_i64");
    if (wide) {
        std::optional<Value> hi;
        if (dst_code) hi = write_of(in, ir::S(*dst_code + 1));
        auto nonzero = [&](V a, V b) {
            const V o = s.m.bin(c, Bin::Or, a, b);
            const V z = s.m.i32(0);
            return s.m.cmp(c, pred::NE, o, z);
        };
        if (name == "s_bcnt0_i32_b64" || name == "s_bcnt1_i32_b64") {
            const V a = half(0, 0);
            const V b = half(0, 1);
            const Ty i32t = s.t.i32;
            const V na = s.op(c, "unaryBits.i32", Attr::ReadNone, i32t, 31, {a});
            const V nb = s.op(c, "unaryBits.i32", Attr::ReadNone, i32t, 31, {b});
            const V ones = s.m.bin(c, Bin::Add, na, nb);
            V r = ones;
            if (name == "s_bcnt0_i32_b64") {
                const V width = s.m.i32(64);
                r = s.m.bin(c, Bin::Sub, width, ones);
            }
            set(lo, Val::i32(r));
            const V z = s.m.i32(0);
            const V sb = s.m.cmp(c, pred::NE, r, z);
            set(scc, Val::bit(sb));
            return;
        }
        if (name == "s_ff1_i32_b64") {
            const V a = half(0, 0);
            const V b = half(0, 1);
            const Ty i32t = s.t.i32;
            const V fa = s.op(c, "unaryBits.i32", Attr::ReadNone, i32t, 32, {a});
            V fb = s.op(c, "unaryBits.i32", Attr::ReadNone, i32t, 32, {b});
            const V z = s.m.i32(0);
            const V k32 = s.m.i32(32);
            const V fb32 = s.m.bin(c, Bin::Add, fb, k32);
            const V none = s.m.cmp(c, pred::EQ, b, z);
            fb = s.m.select(c, none, fb, fb32);
            const V low = s.m.cmp(c, pred::NE, a, z);
            const V r = s.m.select(c, low, fa, fb);
            set(lo, Val::i32(r));
            return;
        }
        if (name == "s_and_b64" || name == "s_or_b64" || name == "s_xor_b64" || name == "s_andn2_b64" ||
            name == "s_orn2_b64" || name == "s_nand_b64" || name == "s_nor_b64" || name == "s_xnor_b64" ||
            name == "s_not_b64") {
            const V ones = s.m.i32(UINT32_MAX);
            std::vector<V> r;
            for (uint8_t h = 0; h < 2; ++h) {
                const V a = half(0, h);
                V xv;
                if (name == "s_not_b64") {
                    xv = s.m.bin(c, Bin::Xor, a, ones);
                } else {
                    V b = half(1, h);
                    if (ir::has(name, "n2")) b = s.m.bin(c, Bin::Xor, b, ones);
                    const std::string_view three = name.substr(2, 3);
                    const Bin op = (three == "and" || three == "nan") ? Bin::And
                                   : (three == "or_" || three == "orn" || three == "nor") ? Bin::Or
                                                                                          : Bin::Xor;
                    xv = s.m.bin(c, op, a, b);
                    if (name == "s_nand_b64" || name == "s_nor_b64" || name == "s_xnor_b64")
                        xv = s.m.bin(c, Bin::Xor, xv, ones);
                }
                r.push_back(xv);
            }
            set(lo, Val::i32(r[0]));
            set(hi, Val::i32(r[1]));
            const V sb = nonzero(r[0], r[1]);
            set(scc, Val::bit(sb));
            return;
        }
        if (name == "s_lshl_b64" || name == "s_lshr_b64" || name == "s_ashr_i64") {
            V a = half(0, 0);
            V b = half(0, 1);
            V n = src32(1);
            const Ty i64t = s.m.int_(64);
            s.flags |= flags::INT64;
            a = s.m.cast(c, Cast::ZExt, a, i64t);
            b = s.m.cast(c, Cast::ZExt, b, i64t);
            const V k32 = s.m.int_const(i64t, 32);
            b = s.m.bin(c, Bin::Shl, b, k32);
            const V xv = s.m.bin(c, Bin::Or, a, b);
            const V k63 = s.m.i32(63);
            n = s.m.bin(c, Bin::And, n, k63);
            n = s.m.cast(c, Cast::ZExt, n, i64t);
            const Bin op = name == "s_lshl_b64" ? Bin::Shl : name == "s_lshr_b64" ? Bin::LShr : Bin::AShr;
            const V r = s.m.bin(c, op, xv, n);
            const V rl = s.m.cast(c, Cast::Trunc, r, s.t.i32);
            V rh = s.m.bin(c, Bin::LShr, r, k32);
            rh = s.m.cast(c, Cast::Trunc, rh, s.t.i32);
            set(lo, Val::i32(rl));
            set(hi, Val::i32(rh));
            const V sb = nonzero(rl, rh);
            set(scc, Val::bit(sb));
            return;
        }
        if (name == "s_mov_b64") {
            const std::pair<uint8_t, std::optional<Value>> both[] = {{uint8_t(0), lo}, {uint8_t(1), hi}};
            for (const auto& [h, v] : both) {
                Val val;
                try {
                    val = Val::i32(half(0, h));
                } catch (const Refused& r) {
                    val = Val::missing(r.why);
                }
                set(v, val);
            }
            return;
        }
        if (name == "s_cselect_b64") {
            const V cond = scc_in(in);
            const std::pair<uint8_t, std::optional<Value>> both[] = {{uint8_t(0), lo}, {uint8_t(1), hi}};
            for (const auto& [h, v] : both) {
                const V a = half(0, h);
                const V b = half(1, h);
                const V r = s.m.select(c, cond, a, b);
                set(v, Val::i32(r));
            }
            return;
        }
        throw Refused{name_why};
    }
    V r;
    std::optional<V> carry;
    if (name == "s_mov_b32") {
        r = src32(0);
    } else if (name == "s_movk_i32") {
        r = sext16();
    } else if (name == "s_cselect_b32") {
        const V cond = scc_in(in);
        const V a = src32(0);
        const V b = src32(1);
        r = s.m.select(c, cond, a, b);
    } else if (name == "s_sext_i32_i8" || name == "s_sext_i32_i16") {
        const V a = src32(0);
        r = select_bits(a, name == "s_sext_i32_i8" ? 0 : 4, true);
    } else if (name == "s_brev_b32") {
        const V a = src32(0);
        r = s.op(c, "unary.i32", Attr::ReadNone, s.t.i32, 30, {a});
    } else if (name == "s_not_b32") {
        const V a = src32(0);
        const V ones = s.m.i32(UINT32_MAX);
        r = s.m.bin(c, Bin::Xor, a, ones);
    } else if (name == "s_add_u32" || name == "s_add_i32" || name == "s_addk_i32") {
        const V a = src32(0);
        const V b = name == "s_addk_i32" ? sext16() : src32(1);
        r = s.m.bin(c, Bin::Add, a, b);
        if (name == "s_add_u32") {
            carry = s.m.cmp(c, pred::IULT, r, a);
        } else if (signed_scc_on()) {
            // SCC: the signed overflow (both operands' sign differs from
            // the sum's). Left unset, a program that read it was refused.
            const V xa = s.m.bin(c, Bin::Xor, a, r);
            const V xb = s.m.bin(c, Bin::Xor, b, r);
            const V both = s.m.bin(c, Bin::And, xa, xb);
            const V z = s.m.i32(0);
            carry = s.m.cmp(c, pred::SLT, both, z);
        }
    } else if (name == "s_sub_u32" || name == "s_sub_i32") {
        const V a = src32(0);
        const V b = src32(1);
        r = s.m.bin(c, Bin::Sub, a, b);
        if (name == "s_sub_u32") {
            carry = s.m.cmp(c, pred::IULT, a, b);
        } else if (signed_scc_on()) {
            // SCC: the signed overflow (the operands' signs differ and the
            // difference's is not the first's).
            const V xa = s.m.bin(c, Bin::Xor, a, b);
            const V xb = s.m.bin(c, Bin::Xor, a, r);
            const V both = s.m.bin(c, Bin::And, xa, xb);
            const V z = s.m.i32(0);
            carry = s.m.cmp(c, pred::SLT, both, z);
        }
    } else if (name == "s_addc_u32" || name == "s_subb_u32") {
        const V a = src32(0);
        const V b = src32(1);
        const V cin = scc_in(in);
        const auto [rr, k] = add_sub_carry(c, name == "s_addc_u32", a, b, cin);
        r = rr;
        carry = k;
    } else if (name == "s_mul_i32" || name == "s_mulk_i32") {
        const V a = src32(0);
        const V b = name == "s_mulk_i32" ? sext16() : src32(1);
        r = s.m.bin(c, Bin::Mul, a, b);
    } else if (name == "s_mul_hi_u32" || name == "s_mul_hi_i32") {
        const V a = src32(0);
        const V b = src32(1);
        r = mul_hi(a, b, ir::ends(name, "i32"));
    } else if (name == "s_flbit_i32_b32" || name == "s_flbit_i32") {
        const V a = src32(0);
        r = s.op(c, "unaryBits.i32", Attr::ReadNone, s.t.i32, name == "s_flbit_i32_b32" ? 33 : 34, {a});
    } else if (name == "s_bcnt0_i32_b32") {
        const V a = src32(0);
        const V ones = s.op(c, "unaryBits.i32", Attr::ReadNone, s.t.i32, 31, {a});
        const V width = s.m.i32(32);
        r = s.m.bin(c, Bin::Sub, width, ones);
    } else if (name == "s_ff1_i32_b32" || name == "s_bcnt1_i32_b32") {
        const V a = src32(0);
        r = s.op(c, "unaryBits.i32", Attr::ReadNone, s.t.i32, name == "s_ff1_i32_b32" ? 32 : 31, {a});
    } else if (name == "s_bfe_u32" || name == "s_bfe_i32") {
        const V a = src32(0);
        const V b = src32(1);
        const V k16 = s.m.i32(16);
        const V k127 = s.m.i32(0x7F);
        V w = s.m.bin(c, Bin::LShr, b, k16);
        w = s.m.bin(c, Bin::And, w, k127);
        r = bfe(a, b, w, name == "s_bfe_i32");
    } else if (name == "s_and_b32" || name == "s_or_b32" || name == "s_xor_b32" || name == "s_andn2_b32" ||
               name == "s_orn2_b32" || name == "s_nand_b32" || name == "s_nor_b32" || name == "s_xnor_b32") {
        const V a = src32(0);
        V b = src32(1);
        const V ones = s.m.i32(UINT32_MAX);
        if (ir::has(name, "n2")) b = s.m.bin(c, Bin::Xor, b, ones);
        const std::string_view three = name.substr(2, 3);
        const Bin op = (three == "and" || three == "nan")                    ? Bin::And
                       : (three == "or_" || three == "orn" || three == "nor") ? Bin::Or
                                                                              : Bin::Xor;
        r = s.m.bin(c, op, a, b);
        if (name == "s_nand_b32" || name == "s_nor_b32" || name == "s_xnor_b32") r = s.m.bin(c, Bin::Xor, r, ones);
    } else if (name == "s_lshl_b32" || name == "s_lshr_b32" || name == "s_ashr_i32") {
        const V a = src32(0);
        V b = src32(1);
        const V k31 = s.m.i32(31);
        b = s.m.bin(c, Bin::And, b, k31);
        const Bin op = name == "s_lshl_b32" ? Bin::Shl : name == "s_lshr_b32" ? Bin::LShr : Bin::AShr;
        r = s.m.bin(c, op, a, b);
    } else if (name == "s_lshl1_add_u32" || name == "s_lshl2_add_u32" || name == "s_lshl3_add_u32" ||
               name == "s_lshl4_add_u32") {
        const V a = src32(0);
        const V b = src32(1);
        const uint32_t shift = uint32_t(name[6] - '0');
        const V k = s.m.i32(shift);
        const V t = s.m.bin(c, Bin::Shl, a, k);
        r = s.m.bin(c, Bin::Add, t, b);
        const V hi_shift = s.m.i32(32 - shift);
        const V hiv = s.m.bin(c, Bin::LShr, a, hi_shift);
        const V z = s.m.i32(0);
        const V shift_ov = s.m.cmp(c, pred::NE, hiv, z);
        const V add_ov = s.m.cmp(c, pred::IULT, r, t);
        carry = s.m.bin(c, Bin::Or, shift_ov, add_ov);
    } else if (name == "s_min_u32" || name == "s_max_u32" || name == "s_min_i32" || name == "s_max_i32") {
        const V a = src32(0);
        const V b = src32(1);
        const uint8_t p = name == "s_min_u32"   ? pred::IULT
                          : name == "s_max_u32" ? pred::IUGT
                          : name == "s_min_i32" ? pred::SLT
                                                : pred::SGT;
        const V t = s.m.cmp(c, p, a, b);
        r = s.m.select(c, t, a, b);
        carry = t;
    } else if (name == "s_abs_i32") {
        const V a = src32(0);
        const V z = s.m.i32(0);
        const V neg = s.m.cmp(c, pred::SLT, a, z);
        const V n = s.m.bin(c, Bin::Sub, z, a);
        r = s.m.select(c, neg, n, a);
    } else if (name == "s_bitset0_b32" || name == "s_bitset1_b32") {
        if (!ir::present(f.dst)) throw Refused{"a missing operand"};
        const V old = operand(in, f.dst);
        V a = src32(0);
        const V k31 = s.m.i32(31);
        const V one = s.m.i32(1);
        a = s.m.bin(c, Bin::And, a, k31);
        const V bit = s.m.bin(c, Bin::Shl, one, a);
        if (name == "s_bitset1_b32") {
            r = s.m.bin(c, Bin::Or, old, bit);
        } else {
            const V ones = s.m.i32(UINT32_MAX);
            const V nb = s.m.bin(c, Bin::Xor, bit, ones);
            r = s.m.bin(c, Bin::And, old, nb);
        }
    } else if (name == "s_bfm_b32") {
        V a = src32(0);
        V b = src32(1);
        const V k31 = s.m.i32(31);
        const V one = s.m.i32(1);
        a = s.m.bin(c, Bin::And, a, k31);
        b = s.m.bin(c, Bin::And, b, k31);
        V m = s.m.bin(c, Bin::Shl, one, a);
        m = s.m.bin(c, Bin::Sub, m, one);
        r = s.m.bin(c, Bin::Shl, m, b);
    } else {
        throw Refused{name_why};
    }
    set(lo, Val::i32(r));
    if (scc) {
        Val val;
        if (carry) {
            val = Val::bit(*carry);
        } else if (name == "s_mov_b32" || name == "s_movk_i32" || name == "s_cselect_b32" || name == "s_brev_b32" ||
                   name == "s_mul_i32" || name == "s_mulk_i32") {
            return;
        } else if (ir::starts(name, "s_add") || ir::starts(name, "s_sub")) {
            val = Val::missing("the carry of a scalar operation");
        } else {
            const V z = s.m.i32(0);
            val = Val::bit(s.m.cmp(c, pred::NE, r, z));
        }
        vals[*scc] = val;
    }
}

std::pair<V, V> Lower::add_sub_carry(size_t c, bool add, V a, V b, std::optional<V> cin) {
    const Bin op = add ? Bin::Add : Bin::Sub;
    V r = s.m.bin(c, op, a, b);
    V carry = add ? s.m.cmp(c, pred::IULT, r, a) : s.m.cmp(c, pred::IULT, a, b);
    if (cin) {
        const V one = s.m.cast(c, Cast::ZExt, *cin, s.t.i32);
        const V t = r;
        r = s.m.bin(c, op, t, one);
        const V edge = s.m.i32(add ? UINT32_MAX : 0);
        const V at_edge = s.m.cmp(c, pred::EQ, t, edge);
        const V more = s.m.bin(c, Bin::And, *cin, at_edge);
        carry = s.m.bin(c, Bin::Or, carry, more);
    }
    return {r, carry};
}

V Lower::scc_in(const ir::Inst& in) {
    const auto v = read_of(in, ir::kScc);
    if (!v) throw Refused{"an unread SCC"};
    const Val g = get(*v);
    if (g.kind != Val::Bit) throw Refused{"SCC without a value"};
    return g.v;
}

}  // namespace vicious::shader::emit
