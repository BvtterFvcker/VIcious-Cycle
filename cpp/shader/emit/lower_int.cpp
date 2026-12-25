// The lowering's 32-bit integer vector operations and the vector compares
// that make lane masks (see lower.h).
#include <algorithm>
#include <array>
#include <bit>

#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;

namespace {

// The host's one operation for "the value that compares so": IMax, IMin, UMax, UMin.
uint32_t i32_order(uint8_t p) {
    switch (p) {
    case pred::SGT: return 37;
    case pred::SLT: return 38;
    case pred::IUGT: return 39;
    default: return 40;
    }
}

}  // namespace

// TemporalResolve2_Opaque holds the reflections a group smooths in a shared block of 8 x 8
// traced texels: the 4 x 4 the group covers at half-size tracing, and two on each side. Where
// the reflections are traced at the full size the group covers 8 x 8 itself, so the block began
// two texels before it and ended two texels into its second half: the pixels behind read past
// the block, a texel's color part from one place and part from another (blue and yellow dots).
// There the block begins at the group's own first texel, and a pixel's neighbors, two on each
// side, stay inside it. At half size every place is inside already and nothing changes.
//
// The places are made by these adds: -2 on the group's first texel (v8 and v9, in place), the
// column (v_add_lshl_u32), the rows before the pixel's (-2 or -1 on v11) and the rows after it
// (1 or 2 on the place v39, whose low three bits are the row).
std::optional<V> Lower::resolve_place(const ir::Inst& in, std::string_view name) {
    if (!trace_ratio || by_hash::current_hash() != RESOLVE_OPAQUE) return std::nullopt;
    const size_t c = cur;
    const auto& f = in.fields;
    const auto inside = [&](V x) {
        const V zero = s.m.i32(0), last = s.m.i32(7);
        x = s.m.select(c, s.m.cmp(c, pred::SLT, x, zero), zero, x);
        return s.m.select(c, s.m.cmp(c, pred::SGT, x, last), last, x);
    };
    if (name == "v_add_lshl_u32") {
        const V column = inside(s.m.bin(c, Bin::Add, src(in, 0), src(in, 1)));
        return s.m.bin(c, Bin::Shl, column, s.m.i32(3));
    }
    if (name != "v_add_nc_u32" || f.list_len < 2 || !is_const(f.list[0]) || !is_vector(f.list[1])) return std::nullopt;
    const uint8_t by = f.list[0].a, of = f.list[1].a;  // 129, 130: 1, 2; 193, 194: -1, -2
    const V place = src(in, 1);
    if (by == 194 && (of == 8 || of == 9) && f.dst.a == of) {
        const V full = s.m.cmp(c, pred::OEQ, *trace_ratio, s.m.f32(0x3F800000u));
        return s.m.select(c, full, place, s.m.bin(c, Bin::Add, place, src(in, 0)));
    }
    if ((by == 193 || by == 194) && of == 11) return inside(s.m.bin(c, Bin::Add, place, src(in, 0)));
    if ((by == 129 || by == 130) && of == 39) {
        const V column = s.m.bin(c, Bin::And, place, s.m.i32(~7u));
        const V row = inside(s.m.bin(c, Bin::Add, s.m.bin(c, Bin::And, place, s.m.i32(7)), src(in, 0)));
        return s.m.bin(c, Bin::Or, column, row);
    }
    return std::nullopt;
}

V Lower::integer(const ir::Inst& in, std::string_view name) {
    const size_t c = cur;
    auto ss = [&](size_t k) { return src(in, k); };
    if (const auto place = resolve_place(in, name)) return *place;
    auto k = [&](uint32_t n) { return s.m.i32(n); };
    auto m31 = [&](V xv) {
        const V k31 = s.m.i32(31);
        return s.m.bin(c, Bin::And, xv, k31);
    };
    auto is = [&](std::initializer_list<std::string_view> l) {
        for (const auto n : l)
            if (name == n) return true;
        return false;
    };
    if (is({"v_and_b32", "v_or_b32", "v_xor_b32", "v_add_nc_u32", "v_sub_nc_u32", "v_subrev_nc_u32",
            "v_mul_lo_u32"})) {
        V a = ss(0);
        V b = ss(1);
        Bin op;
        if (name == "v_and_b32") op = Bin::And;
        else if (name == "v_or_b32") op = Bin::Or;
        else if (name == "v_xor_b32") op = Bin::Xor;
        else if (name == "v_add_nc_u32") op = Bin::Add;
        else if (name == "v_sub_nc_u32") op = Bin::Sub;
        else if (name == "v_subrev_nc_u32") {
            op = Bin::Sub;
            std::swap(a, b);
        } else op = Bin::Mul;
        return s.m.bin(c, op, a, b);
    }
    if (name == "v_xnor_b32") {
        const V a = ss(0);
        const V b = ss(1);
        const V xv = s.m.bin(c, Bin::Xor, a, b);
        const V ones = k(UINT32_MAX);
        return s.m.bin(c, Bin::Xor, xv, ones);
    }
    if (name == "v_not_b32") {
        const V a = ss(0);
        const V ones = k(UINT32_MAX);
        return s.m.bin(c, Bin::Xor, a, ones);
    }
    if (is({"v_lshlrev_b32", "v_lshrrev_b32", "v_ashrrev_i32"})) {
        V sh = ss(0);
        const V a = ss(1);
        sh = m31(sh);
        const Bin op = name == "v_lshlrev_b32" ? Bin::Shl : name == "v_lshrrev_b32" ? Bin::LShr : Bin::AShr;
        return s.m.bin(c, op, a, sh);
    }
    if (is({"v_lshl_add_u32", "v_lshl_or_b32", "v_add_lshl_u32", "v_and_or_b32", "v_or3_b32", "v_xad_u32",
            "v_add3_u32", "v_xor3_b32"})) {
        const V a = ss(0);
        V b = ss(1);
        V d = ss(2);
        if (name == "v_lshl_add_u32" || name == "v_lshl_or_b32") {
            b = m31(b);
            const V t = s.m.bin(c, Bin::Shl, a, b);
            return s.m.bin(c, name == "v_lshl_add_u32" ? Bin::Add : Bin::Or, t, d);
        }
        if (name == "v_add_lshl_u32") {
            const V t = s.m.bin(c, Bin::Add, a, b);
            d = m31(d);
            return s.m.bin(c, Bin::Shl, t, d);
        }
        Bin o1, o2;
        if (name == "v_and_or_b32") o1 = Bin::And, o2 = Bin::Or;
        else if (name == "v_or3_b32") o1 = Bin::Or, o2 = Bin::Or;
        else if (name == "v_xad_u32") o1 = Bin::Xor, o2 = Bin::Add;
        else if (name == "v_add3_u32") o1 = Bin::Add, o2 = Bin::Add;
        else o1 = Bin::Xor, o2 = Bin::Xor;
        const V t = s.m.bin(c, o1, a, b);
        return s.m.bin(c, o2, t, d);
    }
    if (name == "v_mul_u32_u24" || name == "v_mul_i32_i24") {
        V a = ss(0);
        V b = ss(1);
        const V sh = k(8);
        const Bin op = name == "v_mul_i32_i24" ? Bin::AShr : Bin::LShr;
        a = s.m.bin(c, Bin::Shl, a, sh);
        a = s.m.bin(c, op, a, sh);
        b = s.m.bin(c, Bin::Shl, b, sh);
        b = s.m.bin(c, op, b, sh);
        return s.m.bin(c, Bin::Mul, a, b);
    }
    if (name == "v_bfe_u32" || name == "v_bfe_i32") {
        const V a = ss(0);
        const V off = ss(1);
        V w = ss(2);
        w = m31(w);
        return bfe(a, off, w, name == "v_bfe_i32", false);
    }
    if (name == "v_bfi_b32") {
        const V m = ss(0);
        const V a = ss(1);
        const V b = ss(2);
        const V ones = k(UINT32_MAX);
        const V nm = s.m.bin(c, Bin::Xor, m, ones);
        const V xv = s.m.bin(c, Bin::And, m, a);
        const V y = s.m.bin(c, Bin::And, nm, b);
        return s.m.bin(c, Bin::Or, xv, y);
    }
    if (is({"v_max_i32", "v_min_i32", "v_max_u32", "v_min_u32"})) {
        const V a = ss(0);
        const V b = ss(1);
        const uint8_t p = name == "v_max_i32"   ? pred::SGT
                          : name == "v_min_i32" ? pred::SLT
                          : name == "v_max_u32" ? pred::IUGT
                                                : pred::IULT;
        return s.op(c, "binary.i32", Attr::ReadNone, s.t.i32, i32_order(p), {a, b});
    }
    if (name == "v_mul_hi_u32" || name == "v_mul_hi_i32") {
        const V a = ss(0);
        const V b = ss(1);
        return mul_hi(a, b, name == "v_mul_hi_i32");
    }
    if (name == "v_alignbit_b32" || name == "v_alignbyte_b32") {
        const V a = ss(0);
        const V b = ss(1);
        V sh = ss(2);
        if (name == "v_alignbyte_b32") {
            const V three = k(3);
            const V t = s.m.bin(c, Bin::And, sh, three);
            const V k3 = k(3);
            sh = s.m.bin(c, Bin::Shl, t, k3);
        } else {
            sh = m31(sh);
        }
        const V k32 = k(32);
        const V lo = s.m.bin(c, Bin::LShr, b, sh);
        V amount = s.m.bin(c, Bin::Sub, k32, sh);
        amount = m31(amount);
        V hi = s.m.bin(c, Bin::Shl, a, amount);
        const V zero = k(0);
        const V none = s.m.cmp(c, pred::EQ, sh, zero);
        hi = s.m.select(c, none, zero, hi);
        return s.m.bin(c, Bin::Or, lo, hi);
    }
    if (name == "v_bfrev_b32") {
        const V a = ss(0);
        return s.op(c, "unary.i32", Attr::ReadNone, s.t.i32, 30, {a});
    }
    if (name == "v_bcnt_u32_b32") {
        const V a = ss(0);
        const V b = ss(1);
        const V n = s.op(c, "unaryBits.i32", Attr::ReadNone, s.t.i32, 31, {a});
        return s.m.bin(c, Bin::Add, n, b);
    }
    if (name == "v_mad_u32_u24" || name == "v_mad_i32_i24") {
        V a = ss(0);
        V b = ss(1);
        const V d = ss(2);
        const V sh = k(8);
        const Bin op = name == "v_mad_i32_i24" ? Bin::AShr : Bin::LShr;
        a = s.m.bin(c, Bin::Shl, a, sh);
        a = s.m.bin(c, op, a, sh);
        b = s.m.bin(c, Bin::Shl, b, sh);
        b = s.m.bin(c, op, b, sh);
        const V m = s.m.bin(c, Bin::Mul, a, b);
        return s.m.bin(c, Bin::Add, m, d);
    }
    if (is({"v_min3_i32", "v_max3_i32", "v_min3_u32", "v_max3_u32", "v_med3_i32", "v_med3_u32"})) {
        const V a = ss(0);
        const V b = ss(1);
        const V d = ss(2);
        const bool is_signed = ir::ends(name, "i32");
        const uint8_t lt = is_signed ? pred::SLT : pred::IULT;
        const uint8_t gt = is_signed ? pred::SGT : pred::IUGT;
        auto pick = [&](uint8_t p, V xv, V y) {
            return s.op(c, "binary.i32", Attr::ReadNone, s.t.i32, i32_order(p), {xv, y});
        };
        const std::string_view kind = name.substr(2, 4);
        if (kind == "min3") {
            const V t = pick(lt, a, b);
            return pick(lt, t, d);
        }
        if (kind == "max3") {
            const V t = pick(gt, a, b);
            return pick(gt, t, d);
        }
        // Between two constants: the clamp.
        const std::array<V, 3> of{a, b, d};
        for (size_t n = 0; n < 3; ++n) {
            const auto k0 = s.m.int_value(of[(n + 1) % 3]), k1 = s.m.int_value(of[(n + 2) % 3]);
            if (!k0 || !k1 || s.m.int_value(of[n])) continue;
            const uint32_t u0 = uint32_t(*k0), u1 = uint32_t(*k1);
            const bool up = is_signed ? int32_t(u0) <= int32_t(u1) : u0 <= u1;
            return pick(lt, pick(gt, of[n], k(up ? u0 : u1)), k(up ? u1 : u0));
        }
        const V lo = pick(lt, a, b);
        const V hi = pick(gt, a, b);
        const V t = pick(lt, hi, d);
        return pick(gt, lo, t);
    }
    if (name == "v_perm_b32") {
        const auto& v = in.fields;
        uint32_t sel;
        if (v.list_len > 2 && is_literal(v.list[2])) {
            sel = v.list[2].value;
        } else if (v.list_len > 2 && is_const(v.list[2])) {
            const auto xv = resource::inline_constant(v.list[2].a);
            if (!xv) throw Refused{in.name.data()};
            sel = *xv;
        } else {
            const V a = ss(0);
            const V b = ss(1);
            const V sv = ss(2);
            V r = k(0);
            for (uint32_t i = 0; i < 4; ++i) {
                const V sh = k(8 * i);
                const V ff = k(0xFF);
                V sl = s.m.bin(c, Bin::LShr, sv, sh);
                sl = s.m.bin(c, Bin::And, sl, ff);
                const V four = k(4);
                const V zero = k(0);
                V high = s.m.bin(c, Bin::And, sl, four);
                high = s.m.cmp(c, pred::NE, high, zero);
                const V word = s.m.select(c, high, a, b);
                const V three = k(3);
                const V index = s.m.bin(c, Bin::And, sl, three);
                const V bits = s.m.bin(c, Bin::Shl, index, three);
                const V xv = s.m.bin(c, Bin::LShr, word, bits);
                V byte = s.m.bin(c, Bin::And, xv, ff);
                const std::tuple<uint32_t, V, uint32_t> lanes[4] = {{8, b, 15}, {9, b, 31}, {10, a, 15}, {11, a, 31}};
                for (const auto& [n, from, bit] : lanes) {
                    const V amount = k(31 - bit);
                    V t = s.m.bin(c, Bin::Shl, from, amount);
                    const V k31 = k(31);
                    t = s.m.bin(c, Bin::AShr, t, k31);
                    t = s.m.bin(c, Bin::And, t, ff);
                    const V kn = k(n);
                    const V on = s.m.cmp(c, pred::EQ, sl, kn);
                    byte = s.m.select(c, on, t, byte);
                }
                const V k12 = k(12);
                const V z = k(0);
                const V is12 = s.m.cmp(c, pred::EQ, sl, k12);
                byte = s.m.select(c, is12, z, byte);
                const V above = s.m.cmp(c, pred::IUGT, sl, k12);
                byte = s.m.select(c, above, ff, byte);
                const V at = k(8 * i);
                byte = s.m.bin(c, Bin::Shl, byte, at);
                r = s.m.bin(c, Bin::Or, r, byte);
            }
            return r;
        }
        const V a = ss(0);
        const V b = ss(1);
        V r = k(0);
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t pk = sel >> (8 * i) & 0xFF;
            V byte;
            if (pk <= 7) {
                const V from = pk < 4 ? b : a;
                const uint32_t n = pk < 4 ? pk : pk - 4;
                const V sh = k(8 * n);
                const V t = s.m.bin(c, Bin::LShr, from, sh);
                const V ff = k(0xFF);
                byte = s.m.bin(c, Bin::And, t, ff);
            } else if (pk <= 11) {
                const V from = pk < 10 ? b : a;
                const uint32_t bit = pk % 2 == 0 ? 15 : 31;
                const V amount = k(31 - bit);
                V t = s.m.bin(c, Bin::Shl, from, amount);
                const V k31 = k(31);
                t = s.m.bin(c, Bin::AShr, t, k31);
                const V ff = k(0xFF);
                byte = s.m.bin(c, Bin::And, t, ff);
            } else if (pk == 12) {
                continue;
            } else {
                byte = k(0xFF);
            }
            const V at = k(8 * i);
            byte = s.m.bin(c, Bin::Shl, byte, at);
            r = s.m.bin(c, Bin::Or, r, byte);
        }
        return r;
    }
    if (name == "v_bfm_b32") {
        V a = ss(0);
        V b = ss(1);
        const V one = k(1);
        a = m31(a);
        b = m31(b);
        V m = s.m.bin(c, Bin::Shl, one, a);
        m = s.m.bin(c, Bin::Sub, m, one);
        return s.m.bin(c, Bin::Shl, m, b);
    }
    if (name == "v_cvt_pk_u8_f32") {
        V f = fsrc(in, 0);
        const V b = ss(1);
        V d = ss(2);
        f = unary(26, f);
        const V zero = s.m.f32(0);
        const V max = s.m.f32(std::bit_cast<uint32_t>(255.0f));
        f = binary(35, f, zero);
        f = binary(36, f, max);
        V xv = s.m.cast(c, Cast::FpToUi, f, s.t.i32);
        const V three = k(3);
        const V k3 = k(3);
        V sh = s.m.bin(c, Bin::And, b, three);
        sh = s.m.bin(c, Bin::Shl, sh, k3);
        xv = s.m.bin(c, Bin::Shl, xv, sh);
        const V ff = k(0xFF);
        V hole = s.m.bin(c, Bin::Shl, ff, sh);
        const V ones = k(UINT32_MAX);
        hole = s.m.bin(c, Bin::Xor, hole, ones);
        d = s.m.bin(c, Bin::And, d, hole);
        return s.m.bin(c, Bin::Or, d, xv);
    }
    if (name == "v_ffbl_b32") {
        const V a = ss(0);
        return s.op(c, "unaryBits.i32", Attr::ReadNone, s.t.i32, 32, {a});
    }
    if (name == "v_mbcnt_lo_u32_b32" || name == "v_mbcnt_hi_u32_b32") {
        const V a = ss(0);
        const V b = ss(1);
        // The mask is literal -1: every lane below this one.
        const bool all_lanes = in.fields.list_len > 0 && is_const(in.fields.list[0]) && in.fields.list[0].a == 193;
        if (mask_data == MaskData::Host) {
            const auto& v = in.fields;
            bool host = false;
            if (all_lanes) {
                host = true;
            } else if (v.list_len > 0 && is_scalar(v.list[0])) {
                if (const auto m = read_of(in, ir::S(v.list[0].a)))
                    host = std::any_of(x.st.masks.begin(), x.st.masks.end(), [&](const auto& e) { return e.first == *m; }) ||
                       std::any_of(x.st.highs.begin(), x.st.highs.end(), [&](const auto& e) { return e.first == *m; });
            }
            if (!host) throw Refused{"v_mbcnt of a mask that is no ballot (console lane layout)"};
            s.flags |= flags::WAVE_OPS;
        } else if (!s.mesh) {
            cross_lane(false);
        }
        V lane = console_lane();
        // A console wave32 pixel program on a card whose pixel waves are wider holds two console
        // waves in one host wave: its count of every lane below asks for the lane's number in its
        // own console wave.
        if (all_lanes && s.pixel && !x.native.wave64 && host_pixel_waves_wider()) lane = m31(lane);
        V below;
        if (name == "v_mbcnt_lo_u32_b32") {
            below = lane;
        } else {
            const V k32 = k(32);
            const V z = k(0);
            const V t = s.m.bin(c, Bin::Sub, lane, k32);
            const V low = s.m.cmp(c, pred::IULT, lane, k32);
            below = s.m.select(c, low, z, t);
        }
        const V one = k(1);
        const V k32 = k(32);
        const V ones = k(UINT32_MAX);
        const V sh = m31(below);
        V m = s.m.bin(c, Bin::Shl, one, sh);
        m = s.m.bin(c, Bin::Sub, m, one);
        const V full = s.m.cmp(c, pred::IUGE, below, k32);
        m = s.m.select(c, full, ones, m);
        const V xv = s.m.bin(c, Bin::And, a, m);
        const V n = s.op(c, "unaryBits.i32", Attr::ReadNone, s.t.i32, 31, {xv});
        return s.m.bin(c, Bin::Add, n, b);
    }
    throw Refused{in.name.data()};
}

void Lower::compare(const ir::Inst& in, std::string_view rest) {
    const size_t us = rest.rfind('_');
    if (us == std::string_view::npos) throw Refused{"a compare"};
    const std::string_view op = rest.substr(0, us);
    const std::string_view ty = rest.substr(us + 1);
    const size_t c = cur;
    V r;
    if ((ty == "f32" || ty == "f16") && op == "class") {
        const bool f16 = ty == "f16";
        // With the mask known, the questions the title asks are one compare of
        // the bits without their sign (so a sign changed in front is nothing).
        if (const auto known = f16 ? std::nullopt : s.m.int_value(src(in, 1))) {
            uint8_t p = 0;
            switch (uint32_t(*known) & 0x3FF) {
            case 0x204: p = pred::EQ; break;    // infinite
            case 0x003: p = pred::IUGT; break;  // not a number
            case 0x1F8: p = pred::IULT; break;  // finite
            case 0x207: p = pred::IUGE; break;  // not finite
            default: break;
            }
            if (p != 0) {
                ir::Inst bare = in;
                bare.fields.abs &= uint8_t{0xFE};
                bare.fields.neg &= uint8_t{0xFE};
                const V bits = as_int(fsrc(bare, 0));
                const V size = s.m.bin(c, Bin::And, bits, s.m.i32(0x7FFFFFFF));
                lane_bits_for(in, s.m.cmp(c, p, size, s.m.i32(0x7F800000)));
                return;
            }
        }
        V xv;
        if (f16) {
            const auto& v = in.fields;
            V h = half_src(in, 0);
            if ((v.abs & 1) != 0) {
                const V m = s.m.i32(0x7FFF);
                h = s.m.bin(c, Bin::And, h, m);
            }
            if ((v.neg & 1) != 0) {
                const V sg = s.m.i32(0x8000);
                h = s.m.bin(c, Bin::Xor, h, sg);
            }
            xv = h;
        } else {
            const V f = fsrc(in, 0);
            xv = as_int(f);
        }
        const V mask = src(in, 1);
        auto k = [&](uint32_t n) { return s.m.i32(n); };
        const uint32_t exp_sh = f16 ? 10 : 23, sign_sh = f16 ? 15 : 31, exp_mask = f16 ? 0x1F : 0xFF,
                       mant_mask = f16 ? 0x03FF : 0x7FFFFF, quiet_bit = f16 ? 0x0200 : 0x400000;
        const V k_exp = k(exp_sh);
        const V k_sign = k(sign_sh);
        const V k_emax = k(exp_mask);
        const V mant = k(mant_mask);
        const V quiet = k(quiet_bit);
        V e = s.m.bin(c, Bin::LShr, xv, k_exp);
        e = s.m.bin(c, Bin::And, e, k_emax);
        const V m = s.m.bin(c, Bin::And, xv, mant);
        const V neg = s.m.bin(c, Bin::LShr, xv, k_sign);
        const V zero = k(0);
        const V e0 = s.m.cmp(c, pred::EQ, e, zero);
        const V emax = s.m.cmp(c, pred::EQ, e, k_emax);
        const V m0 = s.m.cmp(c, pred::EQ, m, zero);
        V q = s.m.bin(c, Bin::And, xv, quiet);
        q = s.m.cmp(c, pred::NE, q, zero);
        const V normal = k(8);
        const V inf = k(9);
        const V zero_c = k(6);
        const V denorm = k(7);
        V t = s.m.select(c, m0, zero_c, denorm);
        t = s.m.select(c, e0, t, normal);
        t = s.m.select(c, emax, inf, t);
        const V eleven = k(11);
        const V mirrored = s.m.bin(c, Bin::Sub, eleven, t);
        const V is_neg = s.m.cmp(c, pred::NE, neg, zero);
        t = s.m.select(c, is_neg, mirrored, t);
        const V one = k(1);
        const V snan = k(0);
        const V nan_class = s.m.select(c, q, one, snan);
        const V yes = s.m.bool_(true);
        V nan = s.m.bin(c, Bin::Xor, m0, yes);
        nan = s.m.bin(c, Bin::And, nan, emax);
        t = s.m.select(c, nan, nan_class, t);
        V bit = s.m.bin(c, Bin::LShr, mask, t);
        bit = s.m.bin(c, Bin::And, bit, one);
        r = s.m.cmp(c, pred::NE, bit, zero);
    } else if (ty == "f32" || ty == "f16") {
        if (op == "f" || op == "tru") {
            lane(in, op == "tru");
            return;
        }
        V a, b;
        if (ty == "f16") {
            a = half_fsrc(in, 0);
            b = half_fsrc(in, 1);
        } else {
            a = fsrc(in, 0);
            b = fsrc(in, 1);
        }
        if (op == "lg") {
            const V lt = s.m.cmp(c, pred::OLT, a, b);
            const V gt = s.m.cmp(c, pred::OGT, a, b);
            r = s.m.bin(c, Bin::Or, lt, gt);
        } else {
            uint8_t p;
            if (op == "lt") p = pred::OLT;
            else if (op == "eq") p = pred::OEQ;
            else if (op == "le") p = pred::OLE;
            else if (op == "gt") p = pred::OGT;
            else if (op == "ge") p = pred::OGE;
            else if (op == "o") p = pred::ORD;
            else if (op == "u") p = pred::UNO;
            else if (op == "nge") p = pred::ULT;
            else if (op == "nlg") p = pred::UEQ;
            else if (op == "ngt") p = pred::ULE;
            else if (op == "nle") p = pred::UGT;
            else if (op == "neq") p = pred::UNE;
            else if (op == "nlt") p = pred::UGE;
            else throw Refused{in.name.data()};
            r = s.m.cmp(c, p, a, b);
        }
    } else if (ty == "u64" || ty == "i64" || ty == "u32" || ty == "i32" || ty == "u16" || ty == "i16") {
        const bool wide = ty == "u64" || ty == "i64";
        V a, b;
        if (wide) {
            a = src64(in, 0);
            b = src64(in, 1);
        } else if (ir::ends(ty, "16")) {
            a = half_src(in, 0);
            b = half_src(in, 1);
            if (ty == "i16") {
                const V k16 = s.m.i32(16);
                for (V* xv : {&a, &b}) {
                    const V t = s.m.bin(c, Bin::Shl, *xv, k16);
                    *xv = s.m.bin(c, Bin::AShr, t, k16);
                }
            }
        } else {
            a = src(in, 0);
            b = src(in, 1);
        }
        const bool is_signed = ty[0] == 'i';
        uint8_t p;
        if (op == "eq") p = pred::EQ;
        else if (op == "ne" || op == "lg") p = pred::NE;
        else if (op == "lt") p = is_signed ? pred::SLT : pred::IULT;
        else if (op == "le") p = is_signed ? pred::SLE : pred::IULE;
        else if (op == "gt") p = is_signed ? pred::SGT : pred::IUGT;
        else if (op == "ge") p = is_signed ? pred::SGE : pred::IUGE;
        else if (!wide && (op == "f" || op == "t")) {
            lane(in, op == "t");
            return;
        } else {
            throw Refused{wide ? "a 64-bit compare" : "an integer compare"};
        }
        r = s.m.cmp(c, p, a, b);
        // TemporalResolve1_Alpha smooths the reflections on glass. Its shared block is 8 x 8
        // traced texels: the 4 x 4 a group covers at half-size tracing, and two on each side.
        // A group covers 8 x 8 where the reflections are traced at the full size, so its last
        // columns read past the filled part (blue and yellow dashes, one column in eight) and
        // its last rows the next column's texels. The program has a form that takes one texel
        // of every 2 x 2, for groups with few traced texels; it fits the block, so full-size
        // tracing always takes it: this compare chooses it.
        if (trace_ratio && op == "gt" && ty == "u32" && by_hash::current_hash() != RESOLVE_OPAQUE) {
            const V one = s.m.f32(0x3F800000u);
            const V full = s.m.cmp(c, pred::OEQ, *trace_ratio, one);
            r = s.m.bin(c, Bin::Or, r, full);
            trace_ratio.reset();
        }
    } else {
        throw Refused{in.name.data()};
    }
    lane_bits_for(in, r);
}

void Lower::lane(const ir::Inst& in, std::optional<bool> value) {
    const V b = s.m.bool_(value == true);
    lane_bits_for(in, b);
}

void Lower::lane_bits_for(const ir::Inst& in, V r) {
    const auto& v = in.fields;
    if (v.form != VICIOUS_GFX10_F_VALU) return;
    std::optional<uint8_t> code;
    if (ir::starts(in.name, "v_cmpx")) code = EXEC;
    else if (is_scalar(v.dst)) code = v.dst.a;
    if (code)
        if (const auto lo = write_of(in, ir::S(*code))) lane_bits[*lo] = r;
    for (const auto& w : in.writes) vals.try_emplace(w.second, Val::missing("a lane mask read as data"));
}

}  // namespace vicious::shader::emit
