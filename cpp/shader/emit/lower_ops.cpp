// The lowering's operand readers and float helpers: lane masks as data,
// operands, SDWA selects, float sources, 16-bit narrowing, bit fields,
// median, fraction, trig in turns, high multiplies (see lower.h).
#include <algorithm>
#include <bit>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;

namespace {

bool same_operand(const Operand& a, const Operand& b) {
    return a.kind == b.kind && a.a == b.a && a.b == b.b && a.high == b.high && a.value == b.value;
}

}  // namespace

V Lower::mask_dword(Value v) {
    Value lo = v;
    bool high = false;
    if (const auto h = ix.highs.find(v); h != ix.highs.end()) lo = h->second, high = true;
    const auto mi = ix.masks.find(lo);
    if (mi == ix.masks.end()) throw Refused{LANE_MASK};
    const Bool m = mi->second;
    std::optional<size_t> made_in;
    if (const auto d = def_block.find(lo); d != def_block.end()) made_in = d->second;
    // A program run as two console lanes in each host lane (with_folded) is
    // one host wave per console wave: its control flow is the console's,
    // uniform, so every block it reaches is one every lane runs.
    const bool whole = folded_on() || (exchange && !local && (!made_in || all_lanes(*made_in)));
    if (std::find(x.st.active.begin(), x.st.active.end(), lo) == x.st.active.end() && !whole) {
        if (exchange && !local) need(made_in.value_or(0));
        throw Refused{MASK_ELSEWHERE};
    }
    std::pair<V, V> xy;
    if (const auto it = ballots.find(lo); it != ballots.end()) {
        xy = it->second;
    } else {
        size_t at;
        if (!made_in) at = s.entry;
        else if (*made_in == cur_ir) at = cur;
        else if (tail[*made_in]) at = *tail[*made_in];
        else throw Refused{"a lane mask written after its use"};
        if (!balloting.insert(lo).second) throw Refused{"a lane mask whose lanes depend on its own value"};
        V bit;
        try {
            bit = boolean(m, at);
        } catch (...) {
            balloting.erase(lo);
            throw;
        }
        balloting.erase(lo);
        const Ty i32t = s.t.i32;
        const Ty four = s.m.named_struct("dx.types.fouri32", {i32t, i32t, i32t, i32t});
        const V r = s.op(at, "waveActiveBallot", Attr::NoUnwind, four, 116, {bit});
        s.flags |= flags::WAVE_OPS;
        xy.first = s.m.extract(at, r, 0);
        xy.second = s.m.extract(at, r, 1);
        if (exchange) {
            if (local) {
                if (!local_ok && !local_any) throw Refused{"a lane mask read as data in a half-wave"};
            } else if (!std::get<1>(*exchange) && made_in && !all_lanes(*made_in)) {
                need(*made_in);
                throw Refused{"a lane mask exchanged where not every lane runs"};
            }
            xy = exchange_halves(at, xy.first);
        }
        ballots[lo] = xy;
    }
    return high ? xy.second : xy.first;
}

V Lower::operand(const ir::Inst& inst, const Operand& op) {
    switch (op.kind) {
    case VICIOUS_GFX10_OP_SCALAR: {
        if (op.a == NULL_) return s.m.i32(0);
        const auto v = read_of(inst, ir::S(op.a));
        if (!v) throw Refused{"an unread operand"};
        return i32_of(*v);
    }
    case VICIOUS_GFX10_OP_VECTOR: {
        const auto v = read_of(inst, ir::V(op.a));
        if (!v) throw Refused{"an unread operand"};
        return i32_of(*v);
    }
    case VICIOUS_GFX10_OP_CONST: {
        const auto c = resource::inline_constant(op.a);
        if (!c) throw Refused{"a special operand (vccz, execz, scc, lds_direct)"};
        return s.m.i32(*c);
    }
    case VICIOUS_GFX10_OP_LITERAL: return s.m.i32(op.value);
    case VICIOUS_GFX10_OP_ATTR: throw Refused{"an attribute operand"};
    default: throw Refused{"a missing operand"};
    }
}

V Lower::f16_operand(const ir::Inst& inst, const Operand& op) {
    if (is_const(op) && op.a >= 240 && op.a <= 248) return s.m.i32(inline_f16(op.a));
    return operand(inst, op);
}

V Lower::as_float(V xv) { return s.m.cast(cur, Cast::Bitcast, xv, s.t.f32); }
V Lower::as_int(V f) { return s.m.cast(cur, Cast::Bitcast, f, s.t.i32); }

std::optional<std::pair<uint8_t, bool>> Lower::sdwa_src(const ir::Inst& inst, size_t k) {
    const auto& f = inst.fields;
    if (f.form != VICIOUS_GFX10_F_VALU || !f.has_sdwa || k >= 2) return std::nullopt;
    const uint8_t sel = f.src_sel[k];
    const bool sext = (f.sext >> k & 1) != 0;
    if (sel < 6) return std::pair{sel, sext};
    return std::nullopt;
}

V Lower::select_bits(V xv, uint8_t sel, bool sext) {
    const size_t c = cur;
    const uint32_t width = sel < 4 ? 8 : 16;
    const uint32_t at = sel < 4 ? 8u * sel : 16u * (sel - 4);
    const V left_ = s.m.i32(32 - width - at);
    const V t = s.m.bin(c, Bin::Shl, xv, left_);
    const V right = s.m.i32(32 - width);
    return s.m.bin(c, sext ? Bin::AShr : Bin::LShr, t, right);
}

V Lower::fsrc(const ir::Inst& inst, size_t k) {
    const auto& v = inst.fields;
    if (k >= v.list_len) throw Refused{"a missing operand"};
    const Operand op = v.list[k];
    const auto selected = sdwa_src(inst, k);
    V f;
    if (selected) {
        const V xv = operand(inst, op);
        f = as_float(select_bits(xv, selected->first, selected->second));
    } else if (k == 0 && src0) {
        f = as_float(*src0);
    } else if ((is_vector(op) || is_scalar(op)) && !(is_scalar(op) && op.a == NULL_)) {
        const Reg r = is_vector(op) ? ir::V(op.a) : ir::S(op.a);
        const auto val = read_of(inst, r);
        if (!val) throw Refused{"an unread operand"};
        if (const auto fl = floats.find(*val); fl != floats.end()) f = fl->second;
        else f = as_float(i32_of(*val));
    } else {
        f = as_float(operand(inst, op));
    }
    if ((v.abs >> k & 1) != 0) f = unary(6, f);
    if ((v.neg >> k & 1) != 0) {
        const V z = s.m.f32(0x80000000u);
        f = s.m.bin(cur, Bin::Sub, z, f);
    }
    return f;
}

bool Lower::same_fsrc(const ir::Inst& inst, size_t j, size_t k) const {
    const auto& v = inst.fields;
    if (v.form != VICIOUS_GFX10_F_VALU) return false;
    auto replaced = [&](size_t i) { return i == 0 && src0.has_value(); };
    auto modifiers = [&](size_t i) { return std::pair{v.abs >> i & 1, v.neg >> i & 1}; };
    return j < v.list_len && k < v.list_len && same_operand(v.list[j], v.list[k]) && !replaced(j) && !replaced(k) &&
           sdwa_src(inst, j) == sdwa_src(inst, k) && modifiers(j) == modifiers(k);
}

V Lower::src(const ir::Inst& inst, size_t k) {
    const auto& v = inst.fields;
    if (k >= v.list_len) throw Refused{"a missing operand"};
    const Operand op = v.list[k];
    if ((v.abs >> k & 1) != 0 || (v.neg >> k & 1) != 0) throw Refused{"integer operand modifiers"};
    if (src0 && k == 0) return *src0;
    const V xv = operand(inst, op);
    if (const auto sel = sdwa_src(inst, k)) return select_bits(xv, sel->first, sel->second);
    return xv;
}

V Lower::unary(uint32_t op, V f) { return s.op(cur, "unary.f32", Attr::ReadNone, s.t.f32, op, {f}); }

V Lower::binary(uint32_t op, V a, V b) { return s.op(cur, "binary.f32", Attr::ReadNone, s.t.f32, op, {a, b}); }

V Lower::max_min(bool max, V a, V b) {
    const size_t c = cur;
    const V r = binary(max ? 35 : 36, a, b);
    const V ia = as_int(a);
    const V ib = as_int(b);
    V either = s.m.bin(c, Bin::Or, ia, ib);
    const V magnitude = s.m.i32(0x7FFFFFFF);
    either = s.m.bin(c, Bin::And, either, magnitude);
    const V zero = s.m.i32(0);
    const V zeros = s.m.cmp(c, pred::EQ, either, zero);
    const V sign = s.m.bin(c, max ? Bin::And : Bin::Or, ia, ib);
    const V is_signed = as_float(sign);
    return s.m.select(c, zeros, is_signed, r);
}

V Lower::fmad(V a, V b, V c) { return s.op(cur, "tertiary.f32", Attr::ReadNone, s.t.f32, 46, {a, b, c}); }

V Lower::f16_narrow(V f, const char* kind, bool exact) {
    const bool rtz = mode16 == uint8_t(3);
    return f16_bits(f, rtz, kind, exact);
}

V Lower::f16_bits(V f, bool rtz, const char* kind, bool exact) {
    const auto mode = f16native::f16_native();
    if (mode == f16native::F16Native::Off) return f16_emulated(f, rtz);
    const size_t before = s.m.inst_count();
    const bool live = mode == f16native::F16Native::Live;
    const V r = live ? f16_short(f, rtz, exact) : f16_emulated(f, rtz);
    const uint64_t ops = uint64_t(s.m.inst_count() - before);
    f16_sites.add(kind, exact, rtz, live, ops);
    return r;
}

V Lower::f16_short(V f, bool rtz, bool exact) {
    const size_t c = cur;
    const V xv = as_int(f);
    auto k = [&](uint32_t v) { return s.m.i32(v); };
    const V k13 = k(13);
    const V k16 = k(16);
    const V t = s.m.bin(c, Bin::LShr, xv, k16);
    V m = k(0x8000);
    const V sign = s.m.bin(c, Bin::And, t, m);
    m = k(0x7FFFFFFF);
    const V a = s.m.bin(c, Bin::And, xv, m);
    const V bias = k(0x38000000);
    const V rebased = s.m.bin(c, Bin::Sub, a, bias);
    V normal;
    if (exact || rtz) {
        normal = s.m.bin(c, Bin::LShr, rebased, k13);
    } else {
        const V one = k(1);
        V lsb = s.m.bin(c, Bin::LShr, rebased, k13);
        lsb = s.m.bin(c, Bin::And, lsb, one);
        const V half = k(0xFFF);
        V up = s.m.bin(c, Bin::Add, rebased, half);
        up = s.m.bin(c, Bin::Add, up, lsb);
        normal = s.m.bin(c, Bin::LShr, up, k13);
    }
    const V inf = k(0x7C00);
    const V over = s.m.cmp(c, pred::IUGE, normal, inf);
    const V infinity = k(0x7F800000);
    if (rtz && !exact) {
        const V big = k(0x7BFF);
        normal = s.m.select(c, over, big, normal);
        const V is_inf = s.m.cmp(c, pred::EQ, a, infinity);
        normal = s.m.select(c, is_inf, inf, normal);
    } else {
        normal = s.m.select(c, over, inf, normal);
    }
    const V scale = k(0x0C000000);
    V scaled = s.m.bin(c, Bin::Add, a, scale);
    scaled = as_float(scaled);
    if (!exact) scaled = unary(rtz ? 29 : 26, scaled);
    const V den = s.m.cast(c, Cast::FpToUi, scaled, s.t.i32);
    const V min_normal = k(0x38800000);
    const V small = s.m.cmp(c, pred::IULT, a, min_normal);
    V r = s.m.select(c, small, den, normal);
    const V is_nan = s.m.cmp(c, pred::IUGT, a, infinity);
    V payload = s.m.bin(c, Bin::LShr, a, k13);
    const V low10 = k(0x3FF);
    const V quiet = k(0x7E00);
    payload = s.m.bin(c, Bin::And, payload, low10);
    const V nan = s.m.bin(c, Bin::Or, payload, quiet);
    r = s.m.select(c, is_nan, nan, r);
    return s.m.bin(c, Bin::Or, r, sign);
}

V Lower::f16_emulated(V f, bool rtz) {
    const size_t c = cur;
    const V xv = as_int(f);
    auto k = [&](uint32_t v) { return s.m.i32(v); };
    const V k13 = k(13);
    const V k16 = k(16);
    const V k31 = k(31);
    const V t = s.m.bin(c, Bin::LShr, xv, k16);
    V m = k(0x8000);
    const V sign = s.m.bin(c, Bin::And, t, m);
    m = k(0x7FFFFFFF);
    const V a = s.m.bin(c, Bin::And, xv, m);
    const V bias = k(0x38000000);
    const V rebased = s.m.bin(c, Bin::Sub, a, bias);
    V normal;
    if (rtz) {
        normal = s.m.bin(c, Bin::LShr, rebased, k13);
    } else {
        const V one = k(1);
        V lsb = s.m.bin(c, Bin::LShr, rebased, k13);
        lsb = s.m.bin(c, Bin::And, lsb, one);
        const V half = k(0xFFF);
        V up = s.m.bin(c, Bin::Add, rebased, half);
        up = s.m.bin(c, Bin::Add, up, lsb);
        normal = s.m.bin(c, Bin::LShr, up, k13);
    }
    const V inf = k(0x7C00);
    const V big = k(rtz ? 0x7BFF : 0x7C00);
    const V over = s.m.cmp(c, pred::IUGE, normal, inf);
    normal = s.m.select(c, over, big, normal);
    const V infinity = k(0x7F800000);
    const V is_inf = s.m.cmp(c, pred::EQ, a, infinity);
    normal = s.m.select(c, is_inf, inf, normal);
    const V k23 = k(23);
    const V e = s.m.bin(c, Bin::LShr, a, k23);
    const V k126 = k(126);
    V sh = s.m.bin(c, Bin::Sub, k126, e);
    const V far = s.m.cmp(c, pred::IUGT, sh, k31);
    sh = s.m.select(c, far, k31, sh);
    const V frac = k(0x7FFFFF);
    const V hidden = k(0x800000);
    const V zero = k(0);
    V mant = s.m.bin(c, Bin::And, a, frac);
    mant = s.m.bin(c, Bin::Or, mant, hidden);
    const V f32_denormal = s.m.cmp(c, pred::EQ, e, zero);
    mant = s.m.select(c, f32_denormal, zero, mant);
    const V q = s.m.bin(c, Bin::LShr, mant, sh);
    V den;
    if (rtz) {
        den = q;
    } else {
        const V one = k(1);
        const V s1 = s.m.bin(c, Bin::Sub, sh, one);
        V half = s.m.bin(c, Bin::LShr, mant, s1);
        half = s.m.bin(c, Bin::And, half, one);
        V below = s.m.bin(c, Bin::Shl, one, s1);
        below = s.m.bin(c, Bin::Sub, below, one);
        V rest = s.m.bin(c, Bin::And, mant, below);
        rest = s.m.cmp(c, pred::NE, rest, zero);
        rest = s.m.cast(c, Cast::ZExt, rest, s.t.i32);
        const V lsb = s.m.bin(c, Bin::And, q, one);
        const V tie = s.m.bin(c, Bin::Or, rest, lsb);
        const V up = s.m.bin(c, Bin::And, half, tie);
        den = s.m.bin(c, Bin::Add, q, up);
    }
    const V min_normal = k(0x38800000);
    const V small = s.m.cmp(c, pred::IULT, a, min_normal);
    V r = s.m.select(c, small, den, normal);
    const V is_nan = s.m.cmp(c, pred::IUGT, a, infinity);
    V payload = s.m.bin(c, Bin::LShr, a, k13);
    const V low10 = k(0x3FF);
    const V quiet = k(0x7E00);
    payload = s.m.bin(c, Bin::And, payload, low10);
    const V nan = s.m.bin(c, Bin::Or, payload, quiet);
    r = s.m.select(c, is_nan, nan, r);
    return s.m.bin(c, Bin::Or, r, sign);
}

V Lower::bfe(V a, V off, V width, bool is_signed, bool wide) {
    const size_t c = cur;
    const V k31 = s.m.i32(31);
    const V k32 = s.m.i32(32);
    const V zero = s.m.i32(0);
    const V one = s.m.i32(1);
    const V ones = s.m.i32(UINT32_MAX);
    off = s.m.bin(c, Bin::And, off, k31);
    if (native_bfe_on()) {
        // DXIL's Ibfe (51) and Ubfe (52), (width, offset, value): both take
        // the width and offset's low five bits, a width of 0 gives 0, and a
        // field past bit 31 ends there, as the console's extract. A width
        // of 32 or more (s_bfe's seven bits) is every bit from the offset.
        const V w = s.m.bin(c, Bin::And, width, k31);
        const V r = s.op(c, "tertiary.i32", Attr::ReadNone, s.t.i32, is_signed ? 51 : 52, {w, off, a});
        if (!wide) return r;
        const V full = s.m.cmp(c, pred::IUGE, width, k32);
        const V shifted = s.m.bin(c, is_signed ? Bin::AShr : Bin::LShr, a, off);
        return s.m.select(c, full, shifted, r);
    }
    const V shifted = s.m.bin(c, is_signed ? Bin::AShr : Bin::LShr, a, off);
    const V full = s.m.cmp(c, pred::IUGE, width, k32);
    const V w = s.m.bin(c, Bin::And, width, k31);
    V mask = s.m.bin(c, Bin::Shl, one, w);
    mask = s.m.bin(c, Bin::Sub, mask, one);
    mask = s.m.select(c, full, ones, mask);
    const V r = s.m.bin(c, Bin::And, shifted, mask);
    if (!is_signed) return r;
    V left_ = s.m.bin(c, Bin::Sub, k32, w);
    left_ = s.m.bin(c, Bin::And, left_, k31);
    V t = s.m.bin(c, Bin::Shl, r, left_);
    t = s.m.bin(c, Bin::AShr, t, left_);
    const V is0 = s.m.cmp(c, pred::EQ, w, zero);
    const V keep = s.m.bin(c, Bin::Or, full, is0);
    return s.m.select(c, keep, r, t);
}

V Lower::is_nan_f32(V f) {
    const size_t c = cur;
    const V bits = as_int(f);
    const V mask = s.m.i32(0x7FFFFFFF);
    const V abs = s.m.bin(c, Bin::And, bits, mask);
    const V inf = s.m.i32(0x7F800000);
    return s.m.cmp(c, pred::IUGT, abs, inf);
}

V Lower::med3(V a, V b, V third) {
    const size_t c = cur;
    const V lo = binary(36, a, b);
    const V hi = binary(35, a, b);
    const V t = binary(36, hi, third);
    const V median = binary(35, lo, t);
    const V least = binary(36, lo, third);
    const V nan_a = is_nan_f32(a);
    const V nan_b = is_nan_f32(b);
    const V nan_3 = is_nan_f32(third);
    const V nan_ab = s.m.bin(c, Bin::Or, nan_a, nan_b);
    const V nan = s.m.bin(c, Bin::Or, nan_ab, nan_3);
    return s.m.select(c, nan, least, median);
}

V Lower::fract(V a, float threshold, float below_one) {
    const size_t c = cur;
    const V r = unary(22, a);
    const V limit = s.m.f32(std::bit_cast<uint32_t>(threshold));
    const V k = s.m.f32(std::bit_cast<uint32_t>(below_one));
    const V over = s.m.cmp(c, pred::OGE, r, limit);
    return s.m.select(c, over, k, r);
}

V Lower::trig_turns(V xv, bool cosine) {
    const size_t c = cur;
    const V zero = s.m.f32(0);
    const V whole = unary(26, xv);
    V part = s.m.bin(c, Bin::Sub, xv, whole);
    const V is_zero = s.m.cmp(c, pred::OEQ, xv, zero);
    part = s.m.select(c, is_zero, xv, part);
    const V k = s.m.f32(std::bit_cast<uint32_t>(TWO_PI));
    const V angle = s.m.bin(c, Bin::Mul, part, k);
    const V r = unary(cosine ? 12 : 13, angle);
    const V at = s.m.f32(std::bit_cast<uint32_t>(cosine ? 0.25f : 0.5f));
    const V size = unary(6, part);
    const V exact = s.m.cmp(c, pred::OEQ, size, at);
    return s.m.select(c, exact, zero, r);
}

V Lower::mul_hi(V a, V b, bool is_signed) {
    const size_t c = cur;
    const Ty i64t = s.m.int_(64);
    const Cast ext = is_signed ? Cast::SExt : Cast::ZExt;
    a = s.m.cast(c, ext, a, i64t);
    b = s.m.cast(c, ext, b, i64t);
    const V m = s.m.bin(c, Bin::Mul, a, b);
    const V k32 = s.m.int_const(i64t, 32);
    const V hi = s.m.bin(c, Bin::LShr, m, k32);
    s.flags |= flags::INT64;
    return s.m.cast(c, Cast::Trunc, hi, s.t.i32);
}

V Lower::legacy_mul(const ir::Inst& inst, V a, V b) {
    const size_t c = cur;
    if (same_fsrc(inst, 0, 1)) return s.m.bin(c, Bin::Mul, a, a);
    const V m = s.m.bin(c, Bin::Mul, a, b);
    const V zero = s.m.f32(0);
    const V az = s.m.cmp(c, pred::OEQ, a, zero);
    const V bz = s.m.cmp(c, pred::OEQ, b, zero);
    const V z = s.m.bin(c, Bin::Or, az, bz);
    return s.m.select(c, z, zero, m);
}

}  // namespace vicious::shader::emit
