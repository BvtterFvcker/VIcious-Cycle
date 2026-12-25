// The lowering's 64-bit operand helpers and its 16-bit and packed 16-bit
// vector operations (see lower.h).
#include <algorithm>
#include <array>
#include <bit>
#include <numbers>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;

namespace {

constexpr std::array<std::string_view, 6> FLOAT2{"v_add_f16", "v_sub_f16", "v_subrev_f16",
                                                 "v_mul_f16", "v_max_f16", "v_min_f16"};
constexpr std::array<std::string_view, 7> FLOAT3{"v_fma_f16",  "v_mad_f16",  "v_fmac_f16", "v_mac_f16",
                                                 "v_max3_f16", "v_min3_f16", "v_med3_f16"};
constexpr std::array<std::string_view, 14> FLOAT1{
    "v_rcp_f16",   "v_sqrt_f16",  "v_rsq_f16",  "v_log_f16", "v_exp_f16", "v_fract_f16",   "v_trunc_f16",
    "v_floor_f16", "v_ceil_f16",  "v_rndne_f16", "v_sin_f16", "v_cos_f16", "v_cvt_f16_u16", "v_cvt_f16_i16"};
constexpr std::array<std::string_view, 15> INT{
    "v_add_nc_u16",  "v_sub_nc_u16",  "v_subrev_nc_u16", "v_mul_lo_u16", "v_lshlrev_b16",
    "v_lshrrev_b16", "v_ashrrev_i16", "v_max_u16",       "v_max_i16",    "v_min_u16",
    "v_min_i16",     "v_cvt_u16_f16", "v_cvt_i16_f16",   "v_cvt_norm_i16_f16", "v_cvt_norm_u16_f16"};

template <size_t N>
bool listed_in(const std::array<std::string_view, N>& l, std::string_view n) {
    return std::find(l.begin(), l.end(), n) != l.end();
}

// Operations whose f32 result is always a half (or an infinity or a NaN) when
// no output modifier scales it.
constexpr std::array<std::string_view, 9> EXACT{"v_max_f16",   "v_min_f16",  "v_max3_f16",  "v_min3_f16", "v_med3_f16",
                                                "v_trunc_f16", "v_floor_f16", "v_ceil_f16", "v_rndne_f16"};

V fbits(Module& m, float v) { return m.f32(std::bit_cast<uint32_t>(v)); }

}  // namespace

V Lower::src64(const ir::Inst& in, size_t k) {
    const auto& v = in.fields;
    if ((v.abs >> k & 1) != 0 || (v.neg >> k & 1) != 0 || v.has_sdwa || v.dpp != VICIOUS_GFX10_DPP_NONE)
        throw Refused{"64-bit operand modifiers"};
    const size_t c = cur;
    const Ty i64t = s.m.int_(64);
    s.flags |= flags::INT64;
    if (k >= v.list_len) throw Refused{"a missing operand"};
    const Operand op = v.list[k];
    auto reg_pair = [&](Reg r, Reg r1) {
        const auto a = read_of(in, r);
        if (!a) throw Refused{"an unread operand"};
        const V lo = i32_of(*a);
        const auto b = read_of(in, r1);
        if (!b) throw Refused{"an unread operand"};
        const V hi = i32_of(*b);
        return join64(lo, hi);
    };
    if (is_vector(op)) return reg_pair(ir::V(op.a), ir::V(op.a + 1));
    if (is_scalar(op) && op.a != NULL_) return reg_pair(ir::S(op.a), ir::S(op.a + 1));
    if (is_const(op) && op.a >= 128 && op.a <= 208) {
        const auto xv = resource::inline_constant(op.a);
        if (!xv) throw Refused{"a special operand"};
        return s.m.int_const(i64t, int64_t(int32_t(*xv)));
    }
    const V xv = operand(in, op);
    return s.m.cast(c, Cast::ZExt, xv, i64t);
}

std::pair<V, V> Lower::f64_pair(const ir::Inst& in, size_t k) {
    const auto& v = in.fields;
    if (v.has_sdwa || v.dpp != VICIOUS_GFX10_DPP_NONE) throw Refused{"64-bit operand modifiers"};
    if (k >= v.list_len) throw Refused{"a missing operand"};
    const Operand op = v.list[k];
    auto reg_pair = [&](Reg r, Reg r1) {
        const auto a = read_of(in, r);
        if (!a) throw Refused{"an unread operand"};
        const V lo = i32_of(*a);
        const auto b = read_of(in, r1);
        if (!b) throw Refused{"an unread operand"};
        const V hi = i32_of(*b);
        return std::pair{lo, hi};
    };
    V lo, hi;
    if (is_vector(op)) {
        std::tie(lo, hi) = reg_pair(ir::V(op.a), ir::V(op.a + 1));
    } else if (is_scalar(op) && op.a != NULL_) {
        std::tie(lo, hi) = reg_pair(ir::S(op.a), ir::S(op.a + 1));
    } else if (is_const(op) && op.a == 128) {
        lo = s.m.i32(0);
        hi = s.m.i32(0);
    } else if (is_const(op) && op.a >= 240 && op.a <= 248) {
        static constexpr double INLINE_F64[9] = {0.5, -0.5, 1.0, -1.0, 2.0, -2.0, 4.0, -4.0,
                                                 1.0 / (2.0 * std::numbers::pi)};
        const uint64_t bits = std::bit_cast<uint64_t>(INLINE_F64[op.a - 240]);
        lo = s.m.i32(uint32_t(bits));
        hi = s.m.i32(uint32_t(bits >> 32));
    } else if (is_literal(op)) {
        lo = s.m.i32(0);
        hi = s.m.i32(op.value);
    } else {
        throw Refused{"a 64-bit float operand"};
    }
    const size_t c = cur;
    if ((v.abs >> k & 1) != 0) {
        const V mask = s.m.i32(0x7FFFFFFF);
        hi = s.m.bin(c, Bin::And, hi, mask);
    }
    if ((v.neg >> k & 1) != 0) {
        const V sign = s.m.i32(0x80000000u);
        hi = s.m.bin(c, Bin::Xor, hi, sign);
    }
    return {lo, hi};
}

V Lower::f64_to_f32_bits(V lo, V hi) {
    const size_t c = cur;
    auto& m = s.m;
    const V k0 = m.i32(0);
    const V k1 = m.i32(1);
    const V sign_mask = m.i32(0x80000000u);
    const V sign = m.bin(c, Bin::And, hi, sign_mask);
    const V k20 = m.i32(20);
    const V k7ff = m.i32(0x7FF);
    V exp64 = m.bin(c, Bin::LShr, hi, k20);
    exp64 = m.bin(c, Bin::And, exp64, k7ff);
    const V frac_mask = m.i32(0x000FFFFF);
    const V frac_hi = m.bin(c, Bin::And, hi, frac_mask);
    const V frac_any = m.bin(c, Bin::Or, frac_hi, lo);
    const V frac_nz = m.cmp(c, pred::NE, frac_any, k0);
    const V k3 = m.i32(3);
    const V k29 = m.i32(29);
    const V m23_hi = m.bin(c, Bin::Shl, frac_hi, k3);
    const V m23_lo = m.bin(c, Bin::LShr, lo, k29);
    const V m23 = m.bin(c, Bin::Or, m23_hi, m23_lo);
    const V rem_mask = m.i32(0x1FFFFFFF);
    const V rem = m.bin(c, Bin::And, lo, rem_mask);
    const V half_rem = m.i32(0x10000000);
    const V gt_half = m.cmp(c, pred::IUGT, rem, half_rem);
    const V eq_half = m.cmp(c, pred::EQ, rem, half_rem);
    const V m23_odd_bit = m.bin(c, Bin::And, m23, k1);
    const V m23_odd = m.cmp(c, pred::NE, m23_odd_bit, k0);
    const V tie_up = m.bin(c, Bin::And, eq_half, m23_odd);
    const V norm_round = m.bin(c, Bin::Or, gt_half, tie_up);
    const V norm_inc = m.select(c, norm_round, k1, k0);
    const V k896 = m.i32(896);
    const V k23 = m.i32(23);
    const V exp32 = m.bin(c, Bin::Sub, exp64, k896);
    const V exp32_sh = m.bin(c, Bin::Shl, exp32, k23);
    V norm_body = m.bin(c, Bin::Add, exp32_sh, m23);
    norm_body = m.bin(c, Bin::Add, norm_body, norm_inc);
    const V norm_res = m.bin(c, Bin::Or, sign, norm_body);
    const V k897 = m.i32(897);
    const V k32 = m.i32(32);
    const V k31 = m.i32(31);
    const V imp = m.i32(0x00800000);
    const V sig24 = m.bin(c, Bin::Or, imp, m23);
    const V raw_shift = m.bin(c, Bin::Sub, k897, exp64);
    const V lt1 = m.cmp(c, pred::IULT, raw_shift, k1);
    V shift = m.select(c, lt1, k1, raw_shift);
    const V gt23 = m.cmp(c, pred::IUGT, shift, k23);
    shift = m.select(c, gt23, k23, shift);
    const V sub_m = m.bin(c, Bin::LShr, sig24, shift);
    const V inv_shift = m.bin(c, Bin::Sub, k32, shift);
    const V lost = m.bin(c, Bin::Shl, sig24, inv_shift);
    const V round_bit = m.bin(c, Bin::LShr, lost, k31);
    const V round_on = m.cmp(c, pred::NE, round_bit, k0);
    const V low31 = m.i32(0x7FFFFFFF);
    const V lost_lo = m.bin(c, Bin::And, lost, low31);
    const V sticky = m.bin(c, Bin::Or, lost_lo, rem);
    const V sticky_on = m.cmp(c, pred::NE, sticky, k0);
    const V sub_odd_bit = m.bin(c, Bin::And, sub_m, k1);
    const V sub_odd = m.cmp(c, pred::NE, sub_odd_bit, k0);
    const V sub_tie = m.bin(c, Bin::Or, sticky_on, sub_odd);
    const V sub_round = m.bin(c, Bin::And, round_on, sub_tie);
    const V sub_inc = m.select(c, sub_round, k1, k0);
    const V sub_body = m.bin(c, Bin::Add, sub_m, sub_inc);
    const V sub_res = m.bin(c, Bin::Or, sign, sub_body);
    const V k873 = m.i32(873);
    const V eq873 = m.cmp(c, pred::EQ, exp64, k873);
    const V round_min = m.bin(c, Bin::And, eq873, frac_nz);
    const V min_bit = m.select(c, round_min, k1, k0);
    const V under_res = m.bin(c, Bin::Or, sign, min_bit);
    const V is_exp_all = m.cmp(c, pred::EQ, exp64, k7ff);
    const V is_nan = m.bin(c, Bin::And, is_exp_all, frac_nz);
    const V inf_bits = m.i32(0x7F800000);
    const V qnan_bits = m.i32(0x7FC00000);
    const V nan_body = m.bin(c, Bin::Or, qnan_bits, m23);
    const V over_body = m.select(c, is_nan, nan_body, inf_bits);
    const V over_res = m.bin(c, Bin::Or, sign, over_body);
    const V k874 = m.i32(874);
    const V k1151 = m.i32(1151);
    const V is_under = m.cmp(c, pred::IULT, exp64, k874);
    const V is_sub = m.cmp(c, pred::IULT, exp64, k897);
    const V is_over = m.cmp(c, pred::IUGE, exp64, k1151);
    V r = m.select(c, is_over, over_res, norm_res);
    r = m.select(c, is_sub, sub_res, r);
    return m.select(c, is_under, under_res, r);
}

V Lower::join64(V lo, V hi) {
    const size_t c = cur;
    const Ty ty = s.m.int_(64);
    lo = s.m.cast(c, Cast::ZExt, lo, ty);
    hi = s.m.cast(c, Cast::ZExt, hi, ty);
    const V shift = s.m.int_const(ty, 32);
    hi = s.m.bin(c, Bin::Shl, hi, shift);
    return s.m.bin(c, Bin::Or, lo, hi);
}

std::pair<V, V> Lower::split64(V xv) {
    const size_t c = cur;
    const Ty i64t = s.m.int_(64);
    const V k32 = s.m.int_const(i64t, 32);
    const V lo = s.m.cast(c, Cast::Trunc, xv, s.t.i32);
    V hi = s.m.bin(c, Bin::LShr, xv, k32);
    hi = s.m.cast(c, Cast::Trunc, hi, s.t.i32);
    return {lo, hi};
}

V Lower::half_src(const ir::Inst& in, size_t k) {
    const auto& v = in.fields;
    if (k >= v.list_len) throw Refused{"a missing operand"};
    const Operand op = v.list[k];
    bool high = (v.opsel >> k & 1) != 0;
    if (v.has_sdwa) {
        switch (k < 2 ? v.src_sel[k] : 6) {
        case 4: break;
        case 5: high = true; break;
        case 6: break;
        default: throw Refused{"a byte select on a 16-bit operation"};
        }
    }
    V xv = (src0 && k == 0) ? *src0 : f16_operand(in, op);
    const size_t c = cur;
    if (high) {
        const V k16 = s.m.i32(16);
        xv = s.m.bin(c, Bin::LShr, xv, k16);
    }
    const V m = s.m.i32(0xFFFF);
    return s.m.bin(c, Bin::And, xv, m);
}

V Lower::half_fsrc(const ir::Inst& in, size_t k) {
    const auto& v = in.fields;
    const V h = half_src(in, k);
    const Ty f32t = s.t.f32;
    V f = s.op(cur, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {h});
    if ((v.abs >> k & 1) != 0) f = unary(6, f);
    if ((v.neg >> k & 1) != 0) {
        const V z = s.m.f32(0x80000000u);
        f = s.m.bin(cur, Bin::Sub, z, f);
    }
    return f;
}

void Lower::write_half(const ir::Inst& in, V xv, std::optional<V> g) {
    const auto& v = in.fields;
    if (!is_vector(v.dst)) throw Refused{"a 16-bit result outside a VGPR"};
    const uint8_t reg = v.dst.a;
    bool high = (v.opsel >> 3 & 1) != 0;
    bool keep = true;
    bool sign = false;  // the upper half filled with the result's bit 15
    if (v.has_sdwa) {
        const auto sel = v.dst_sel;
        const auto unused = v.dst_unused;
        if (sel == 4 && unused == 2) {
        } else if (sel == 5 && unused == 2) {
            high = true;
        } else if (sel == 4 || sel == 6) {
            keep = false;
            sign = sel == 4 && unused == 1;
        } else if (sel == 5) {
            high = true;
            keep = false;
        } else {
            throw Refused{"an SDWA destination of a 16-bit operation"};
        }
    }
    const size_t c = cur;
    std::optional<V> was;
    if (const auto o = read_of(in, ir::V(reg))) {
        try {
            was = i32_of(*o);
        } catch (const Refused&) {
        }
    }
    const V old = (was && keep) ? *was : s.m.i32(0);
    const V k16 = s.m.i32(16);
    const V low = s.m.i32(0xFFFF);
    xv = s.m.bin(c, Bin::And, xv, low);
    V r;
    if (high) {
        const V o = s.m.bin(c, Bin::And, old, low);
        const V t = s.m.bin(c, Bin::Shl, xv, k16);
        r = s.m.bin(c, Bin::Or, o, t);
    } else if (sign) {
        const V t = s.m.bin(c, Bin::Shl, xv, k16);
        r = s.m.bin(c, Bin::AShr, t, k16);
    } else {
        const V kv = s.m.i32(0xFFFF0000u);
        const V o = s.m.bin(c, Bin::And, old, kv);
        r = s.m.bin(c, Bin::Or, o, xv);
    }
    write_placed(in, ir::V(reg), r, g);
}

bool Lower::valu16(const ir::Inst& in, std::string_view name, std::optional<V> g) {
    if (!listed_in(FLOAT1, name) && !listed_in(FLOAT2, name) && !listed_in(FLOAT3, name) && !listed_in(INT, name) &&
        name != "v_cvt_f16_f32" && name != "v_cvt_f32_f16")
        return false;
    valu16_op(in, name, g);
    return true;
}

void Lower::valu16_op(const ir::Inst& in, std::string_view name, std::optional<V> g) {
    const auto& v = in.fields;
    const size_t c = cur;
    const Ty i32t = s.t.i32;
    const Ty f32t = s.t.f32;
    if (name == "v_cvt_f32_f16") {
        const V f = half_fsrc(in, 0);
        write_f(in, f, g);
        return;
    }
    auto float_result = [&](V f) {
        if (v.omod != 0) {
            static constexpr float FACTOR[4] = {1.0f, 2.0f, 4.0f, 0.5f};
            const V k = fbits(s.m, FACTOR[v.omod & 3]);
            f = s.m.bin(cur, Bin::Mul, f, k);
        }
        if (v.clamp) f = unary(7, f);
        const V h = f16_narrow(f, v.omod == 0 && listed_in(EXACT, name));
        write_half(in, h, g);
    };
    if (name == "v_cvt_f16_f32") {
        float_result(fsrc(in, 0));
        return;
    }
    if (listed_in(FLOAT2, name)) {
        // (a product with a sign changed may give a NaN of the other sign)
        const bool product = name == "v_mul_f16";
        if (f16_card() && v.omod == 0 && !v.clamp && mode16 != uint8_t(3) && !(product && (v.neg & 3) != 0) &&
            (product || name == "v_add_f16" || name == "v_sub_f16" || name == "v_subrev_f16")) {
            const V a = half_src(in, 0);
            const V b = half_src(in, 1);
            const bool turned = name == "v_subrev_f16";
            const Bin op = product ? Bin::Mul : name == "v_add_f16" ? Bin::Add : Bin::Sub;
            const auto two = [&](uint8_t m) { return uint8_t(turned ? (m >> 1 & 1) | (m & 1) << 1 : m & 3); };
            write_half(in, f16_card_op(op, turned ? b : a, turned ? a : b, two(v.abs), two(v.neg)), g);
            return;
        }
        const V a = half_fsrc(in, 0);
        const V b = half_fsrc(in, 1);
        V r;
        if (name == "v_add_f16") r = s.m.bin(c, Bin::Add, a, b);
        else if (name == "v_sub_f16") r = s.m.bin(c, Bin::Sub, a, b);
        else if (name == "v_subrev_f16") r = s.m.bin(c, Bin::Sub, b, a);
        else if (name == "v_mul_f16") r = s.m.bin(c, Bin::Mul, a, b);
        else if (name == "v_max_f16") r = max_min(true, a, b);
        else r = max_min(false, a, b);
        float_result(r);
        return;
    }
    if (listed_in(FLOAT3, name)) {
        // The card's own multiply-add of halves rounds once, as the console's.
        if ((name == "v_fma_f16" || name == "v_fmac_f16") && f16_card() && v.omod == 0 && !v.clamp &&
            mode16 != uint8_t(3)) {
            const bool into = name == "v_fmac_f16";
            const V a = half_src(in, 0), b = half_src(in, 1);
            V third;
            if (into) {
                if (!is_vector(v.dst)) throw Refused{"an accumulator"};
                const auto av = read_of(in, ir::V(v.dst.a));
                if (!av) throw Refused{"an accumulator"};
                third = i32_of(*av);
                if ((v.opsel >> 3 & 1) != 0) third = s.m.bin(c, Bin::LShr, third, s.m.i32(16));
                third = s.m.bin(c, Bin::And, third, s.m.i32(0xFFFF));
            } else {
                third = half_src(in, 2);
            }
            const uint8_t which = into ? 3 : 7;
            write_half(in, f16_card_fma({a, b, third}, uint8_t(v.abs & which), uint8_t(v.neg & which)), g);
            return;
        }
        const V a = half_fsrc(in, 0);
        const V b = half_fsrc(in, 1);
        V acc;
        if (name == "v_fmac_f16" || name == "v_mac_f16") {
            if (!is_vector(v.dst)) throw Refused{"an accumulator"};
            const auto av = read_of(in, ir::V(v.dst.a));
            if (!av) throw Refused{"an accumulator"};
            V xv = i32_of(*av);
            if ((v.opsel >> 3 & 1) != 0) {
                const V k16 = s.m.i32(16);
                xv = s.m.bin(c, Bin::LShr, xv, k16);
            }
            const V m = s.m.i32(0xFFFF);
            xv = s.m.bin(c, Bin::And, xv, m);
            acc = s.op(c, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {xv});
        } else {
            acc = half_fsrc(in, 2);
        }
        V r;
        if (name == "v_fma_f16" || name == "v_fmac_f16" || name == "v_mad_f16" || name == "v_mac_f16") {
            r = fmad(a, b, acc);
        } else if (name == "v_max3_f16") {
            const V t = max_min(true, a, b);
            r = max_min(true, t, acc);
        } else if (name == "v_min3_f16") {
            const V t = max_min(false, a, b);
            r = max_min(false, t, acc);
        } else {
            r = med3(a, b, acc);
        }
        float_result(r);
        return;
    }
    if (listed_in(FLOAT1, name)) {
        V r;
        if (name == "v_cvt_f16_u16" || name == "v_cvt_f16_i16") {
            V xv = half_src(in, 0);
            Cast op;
            if (name == "v_cvt_f16_i16") {
                const V k16 = s.m.i32(16);
                const V t = s.m.bin(c, Bin::Shl, xv, k16);
                xv = s.m.bin(c, Bin::AShr, t, k16);
                op = Cast::SiToFp;
            } else {
                op = Cast::UiToFp;
            }
            r = s.m.cast(c, op, xv, f32t);
        } else if (name == "v_rcp_f16") {
            const V a = half_fsrc(in, 0);
            const V one = fbits(s.m, 1.0f);
            r = s.m.bin(c, Bin::SDiv, one, a);
        } else {
            const V a = half_fsrc(in, 0);
            uint32_t op;
            if (name == "v_sqrt_f16") op = 24;
            else if (name == "v_rsq_f16") op = 25;
            else if (name == "v_log_f16") op = 23;
            else if (name == "v_exp_f16") op = 21;
            else if (name == "v_fract_f16") op = 22;
            else if (name == "v_trunc_f16") op = 29;
            else if (name == "v_floor_f16") op = 27;
            else if (name == "v_ceil_f16") op = 28;
            else if (name == "v_rndne_f16") op = 26;
            else if (name == "v_sin_f16") op = 13;
            else op = 12;
            if (op == 12 || op == 13) r = trig_turns(a, op == 12);
            else if (op == 22) r = fract(a, 1.0f - 1.0f / 4096.0f, 1.0f - 1.0f / 2048.0f);
            else r = unary(op, a);
        }
        float_result(r);
        return;
    }
    if (name == "v_cvt_u16_f16" || name == "v_cvt_i16_f16") {
        if (v.clamp || v.omod != 0) throw Refused{"modifiers on a 16-bit integer operation"};
        const V a = half_fsrc(in, 0);
        const bool u = name == "v_cvt_u16_f16";
        const V lo = fbits(s.m, u ? 0.0f : -32768.0f);
        const V hi = fbits(s.m, u ? 65535.0f : 32767.0f);
        V t = binary(35, a, lo);
        t = binary(36, t, hi);
        V r = s.m.cast(c, Cast::FpToSi, t, i32t);
        const V nan = s.m.cmp(c, pred::UNO, a, a);
        const V z = s.m.i32(0);
        r = s.m.select(c, nan, z, r);
        write_half(in, r, g);
        return;
    }
    if (name == "v_cvt_norm_i16_f16" || name == "v_cvt_norm_u16_f16") {
        if (v.clamp || v.omod != 0) throw Refused{"modifiers on a 16-bit integer operation"};
        const V r = cvt_norm16(in, name == "v_cvt_norm_i16_f16");
        write_half(in, r, g);
        return;
    }
    if (v.clamp || v.omod != 0 || v.abs != 0 || v.neg != 0) throw Refused{"modifiers on a 16-bit integer operation"};
    V a = half_src(in, 0);
    V b = half_src(in, 1);
    const V k16 = s.m.i32(16);
    auto sext = [&](V t0) {
        const V t = s.m.bin(c, Bin::Shl, t0, k16);
        return s.m.bin(c, Bin::AShr, t, k16);
    };
    if (ir::ends(name, "_i16")) {
        a = sext(a);
        b = sext(b);
    }
    const V k15 = s.m.i32(15);
    V r;
    if (name == "v_add_nc_u16") {
        r = s.m.bin(c, Bin::Add, a, b);
    } else if (name == "v_sub_nc_u16") {
        r = s.m.bin(c, Bin::Sub, a, b);
    } else if (name == "v_subrev_nc_u16") {
        r = s.m.bin(c, Bin::Sub, b, a);
    } else if (name == "v_mul_lo_u16") {
        r = s.m.bin(c, Bin::Mul, a, b);
    } else if (name == "v_lshlrev_b16" || name == "v_lshrrev_b16" || name == "v_ashrrev_i16") {
        const V sh = s.m.bin(c, Bin::And, a, k15);
        const V xv = name == "v_ashrrev_i16" ? sext(b) : b;
        const Bin op = name == "v_lshlrev_b16" ? Bin::Shl : name == "v_lshrrev_b16" ? Bin::LShr : Bin::AShr;
        r = s.m.bin(c, op, xv, sh);
    } else {
        const uint8_t p = name == "v_max_u16"   ? pred::IUGT
                          : name == "v_min_u16" ? pred::IULT
                          : name == "v_max_i16" ? pred::SGT
                                                : pred::SLT;
        const V t = s.m.cmp(c, p, a, b);
        r = s.m.select(c, t, a, b);
    }
    write_half(in, r, g);
}

V Lower::cvt_norm16(const ir::Inst& in, bool is_signed) {
    const auto& v = in.fields;
    const size_t c = cur;
    auto k = [&](uint32_t n) { return s.m.i32(n); };
    V h = half_src(in, 0);
    if ((v.abs & 1) != 0) {
        const V m = k(0x7FFF);
        h = s.m.bin(c, Bin::And, h, m);
    }
    if ((v.neg & 1) != 0) {
        const V m = k(0x8000);
        h = s.m.bin(c, Bin::Xor, h, m);
    }
    const uint32_t scale = is_signed ? 0x7FFF : 0xFFFF;
    const V k0 = k(0);
    const V k1 = k(1);
    const V k10 = k(10);
    const V mag_mask = k(0x7FFF);
    const V mag = s.m.bin(c, Bin::And, h, mag_mask);
    const V k15 = k(15);
    V neg = s.m.bin(c, Bin::LShr, h, k15);
    neg = s.m.cmp(c, pred::NE, neg, k0);
    const V ex = s.m.bin(c, Bin::LShr, mag, k10);
    const V man_mask = k(0x3FF);
    const V man = s.m.bin(c, Bin::And, mag, man_mask);
    const V implicit = k(0x400);
    const V normal = s.m.bin(c, Bin::Or, man, implicit);
    const V sub = s.m.cmp(c, pred::EQ, ex, k0);
    const V m = s.m.select(c, sub, man, normal);
    const V k25 = k(25);
    const V s_norm = s.m.bin(c, Bin::Sub, k25, ex);
    const V k24 = k(24);
    const V sh = s.m.select(c, sub, k24, s_norm);
    const V ks = k(scale);
    const V p = s.m.bin(c, Bin::Mul, m, ks);
    const V q = s.m.bin(c, Bin::LShr, p, sh);
    const V one_s = s.m.bin(c, Bin::Shl, k1, sh);
    const V low_mask = s.m.bin(c, Bin::Sub, one_s, k1);
    const V rem = s.m.bin(c, Bin::And, p, low_mask);
    const V half = s.m.bin(c, Bin::LShr, one_s, k1);
    const V above = s.m.cmp(c, pred::IUGT, rem, half);
    const V tie = s.m.cmp(c, pred::EQ, rem, half);
    V odd = s.m.bin(c, Bin::And, q, k1);
    odd = s.m.cmp(c, pred::NE, odd, k0);
    const V tie_up = s.m.bin(c, Bin::And, tie, odd);
    const V up = s.m.bin(c, Bin::Or, above, tie_up);
    V r = s.m.select(c, up, k1, k0);
    r = s.m.bin(c, Bin::Add, q, r);
    const V one_h = k(0x3C00);
    const V big = s.m.cmp(c, pred::IUGE, mag, one_h);
    r = s.m.select(c, big, ks, r);
    const V inf = k(0x7C00);
    const V nan = s.m.cmp(c, pred::IUGT, mag, inf);
    r = s.m.select(c, nan, k0, r);
    if (is_signed) {
        const V n = s.m.bin(c, Bin::Sub, k0, r);
        r = s.m.select(c, neg, n, r);
    } else {
        r = s.m.select(c, neg, k0, r);
    }
    const V m16 = k(0xFFFF);
    return s.m.bin(c, Bin::And, r, m16);
}

V Lower::packed_src(const ir::Inst& in, size_t k, bool high, bool is_float) {
    const auto& v = in.fields;
    if (k >= v.list_len) throw Refused{"a missing operand"};
    const Operand op = v.list[k];
    const bool sel = ((high ? v.opsel_hi : v.opsel) >> k & 1) != 0;
    V xv = is_float ? f16_operand(in, op) : operand(in, op);
    const size_t c = cur;
    if (sel) {
        const V k16 = s.m.i32(16);
        xv = s.m.bin(c, Bin::LShr, xv, k16);
    }
    const V m = s.m.i32(0xFFFF);
    return s.m.bin(c, Bin::And, xv, m);
}

void Lower::packed16(const ir::Inst& in, std::string_view op, std::optional<V> g) {
    const auto& v = in.fields;
    const bool is_float = ir::ends(op, "_f16");
    size_t n;
    if (op == "fma_f16" || op == "mad_u16" || op == "mad_i16") {
        n = 3;
    } else if (op == "add_f16" || op == "mul_f16" || op == "min_f16" || op == "max_f16" || op == "add_u16" ||
               op == "sub_u16" || op == "add_i16" || op == "sub_i16" || op == "mul_lo_u16" || op == "lshlrev_b16" ||
               op == "lshrrev_b16" || op == "ashrrev_i16" || op == "max_u16" || op == "min_u16" ||
               op == "max_i16" || op == "min_i16") {
        n = 2;
    } else {
        throw Refused{"a packed 16-bit operation"};
    }
    if (v.omod != 0 || (!is_float && (v.clamp || v.neg != 0 || v.neg_hi != 0)))
        throw Refused{"modifiers on a packed integer operation"};
    const size_t c = cur;
    const Ty f32t = s.t.f32;
    std::vector<V> halves_;
    const bool card = is_float && (op == "add_f16" || op == "mul_f16") && f16_card() && !v.clamp && mode16 != uint8_t(3) &&
                      !(op == "mul_f16" && ((v.neg | v.neg_hi) & 3) != 0);
    for (const bool high : {false, true}) {
        if (card) {
            const V a = packed_src(in, 0, high, true), b = packed_src(in, 1, high, true);
            halves_.push_back(f16_card_op(op == "add_f16" ? Bin::Add : Bin::Mul, a, b, 0, high ? v.neg_hi : v.neg));
            continue;
        }
        if (op == "fma_f16" && f16_card() && !v.clamp && mode16 != uint8_t(3)) {
            const V a = packed_src(in, 0, high, true), b = packed_src(in, 1, high, true), third = packed_src(in, 2, high, true);
            halves_.push_back(f16_card_fma({a, b, third}, 0, uint8_t((high ? v.neg_hi : v.neg) & 7)));
            continue;
        }
        std::vector<V> xs;
        for (size_t k = 0; k < n; ++k) {
            const V h = packed_src(in, k, high, is_float);
            if (is_float) {
                V f = s.op(c, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {h});
                const uint8_t neg = high ? v.neg_hi : v.neg;
                if ((neg >> k & 1) != 0) {
                    const V z = s.m.f32(0x80000000u);
                    f = s.m.bin(c, Bin::Sub, z, f);
                }
                xs.push_back(f);
            } else {
                xs.push_back(h);
            }
        }
        V r;
        if (is_float) {
            V f;
            if (op == "add_f16") f = s.m.bin(c, Bin::Add, xs[0], xs[1]);
            else if (op == "mul_f16") f = s.m.bin(c, Bin::Mul, xs[0], xs[1]);
            else if (op == "min_f16") f = max_min(false, xs[0], xs[1]);
            else if (op == "max_f16") f = max_min(true, xs[0], xs[1]);
            else f = fmad(xs[0], xs[1], xs[2]);
            if (v.clamp) f = unary(7, f);
            r = f16_narrow(f, op == "min_f16" || op == "max_f16");
        } else {
            const V k16 = s.m.i32(16);
            auto sext = [&](V t0) {
                const V t = s.m.bin(c, Bin::Shl, t0, k16);
                return s.m.bin(c, Bin::AShr, t, k16);
            };
            if (ir::ends(op, "_i16"))
                for (V& xv : xs) xv = sext(xv);
            const V k15 = s.m.i32(15);
            if (op == "add_u16" || op == "add_i16") {
                r = s.m.bin(c, Bin::Add, xs[0], xs[1]);
            } else if (op == "sub_u16" || op == "sub_i16") {
                r = s.m.bin(c, Bin::Sub, xs[0], xs[1]);
            } else if (op == "mul_lo_u16") {
                r = s.m.bin(c, Bin::Mul, xs[0], xs[1]);
            } else if (op == "mad_u16" || op == "mad_i16") {
                const V m = s.m.bin(c, Bin::Mul, xs[0], xs[1]);
                r = s.m.bin(c, Bin::Add, m, xs[2]);
            } else if (op == "lshlrev_b16" || op == "lshrrev_b16" || op == "ashrrev_i16") {
                const V sh = s.m.bin(c, Bin::And, xs[0], k15);
                const Bin o = op == "lshlrev_b16" ? Bin::Shl : op == "lshrrev_b16" ? Bin::LShr : Bin::AShr;
                const V xv = op == "ashrrev_i16" ? sext(xs[1]) : xs[1];
                r = s.m.bin(c, o, xv, sh);
            } else {
                const uint8_t p = op == "max_u16"   ? pred::IUGT
                                  : op == "min_u16" ? pred::IULT
                                  : op == "max_i16" ? pred::SGT
                                                    : pred::SLT;
                const V t = s.m.cmp(c, p, xs[0], xs[1]);
                r = s.m.select(c, t, xs[0], xs[1]);
            }
        }
        const V m = s.m.i32(0xFFFF);
        halves_.push_back(s.m.bin(c, Bin::And, r, m));
    }
    const V k16 = s.m.i32(16);
    const V hi = s.m.bin(c, Bin::Shl, halves_[1], k16);
    const V r = s.m.bin(c, Bin::Or, halves_[0], hi);
    if (!is_vector(v.dst)) throw Refused{"a packed result outside a VGPR"};
    write(in, ir::V(v.dst.a), r, g);
}

}  // namespace vicious::shader::emit
