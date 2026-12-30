// The lowering's operand readers and float helpers: lane masks as data,
// operands, SDWA selects, float sources, 16-bit narrowing, bit fields,
// median, fraction, trig in turns, high multiplies (see lower.h).
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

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

// Whether the host's own maximum and minimum may stand for the console's where
// both sides can be zeros (own_zeros_table: not in every program).
static bool host_orders_zeros() { return ordered_zeros_on() && !by_hash::current_lowering().own_zeros; }

V Lower::max_min(bool max, V a, V b) {
    const size_t c = cur;
    const V r = binary(max ? 35 : 36, a, b);
    // The steps below give two zeros of unlike signs the console's order. They
    // are the host's result wherever one side is a number other than zero, and
    // on a host that orders zeros itself.
    const auto other = [&](V v) {
        const auto bits = s.m.float_bits(v);
        return bits && (*bits & 0x7FFFFFFF) != 0;
    };
    if (host_orders_zeros() || other(a) || other(b)) return r;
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

V Lower::f16_narrow(V f, bool exact) { return f16_short(f, mode16 == uint8_t(3), exact); }

// `op` on two halves (the low 16 bits of `a` and `b`, the rest zero) by the
// card's own 16-bit operation, rounded to nearest even; the modifiers' bits 0
// and 1 are the operands'. (f16_card, env.h)
V Lower::f16_card_op(Bin op, V a, V b, uint8_t abs, uint8_t neg) {
    const size_t c = cur;
    V y[2] = {a, b};
    for (int k = 0; k < 2; ++k) y[k] = card_half(y[k], (abs >> k & 1) != 0, (neg >> k & 1) != 0);
    V r = s.m.bin(c, op, y[0], y[1]);
    r = s.m.cast(c, Cast::Bitcast, r, s.m.int_(16));
    r = s.m.cast(c, Cast::ZExt, r, s.t.i32);
    s.flags |= flags::HALVES;
    return r;
}

// The half in the low 16 bits of `h` as the card's own 16-bit float.
V Lower::card_half(V h, bool abs, bool neg) {
    const size_t c = cur;
    if (abs) h = s.m.bin(c, Bin::And, h, s.m.i32(0x7FFF));
    if (neg) h = s.m.bin(c, Bin::Xor, h, s.m.i32(0x8000));
    h = s.m.cast(c, Cast::Trunc, h, s.m.int_(16));
    return s.m.cast(c, Cast::Bitcast, h, s.m.half_());
}

// y0 * y1 + y2 on three halves by the card's own multiply-add, rounded once,
// as the console's fused one. The modifiers' bits are the operands'. (f16_card)
V Lower::f16_card_fma(std::array<V, 3> y, uint8_t abs, uint8_t neg) {
    const size_t c = cur;
    for (int k = 0; k < 3; ++k) y[k] = card_half(y[k], (abs >> k & 1) != 0, (neg >> k & 1) != 0);
    V r = s.op(c, "tertiary.f16", Attr::ReadNone, s.m.half_(), 46, {y[0], y[1], y[2]});
    r = s.m.cast(c, Cast::Bitcast, r, s.m.int_(16));
    r = s.m.cast(c, Cast::ZExt, r, s.t.i32);
    s.flags |= flags::HALVES;
    return r;
}

// The f32 `f` narrowed to a half's bits as the console narrows it (round to
// nearest even, or toward zero with `rtz`), by operations whose result D3D
// fixes exactly: integer arithmetic, bit casts, rounding to an integer, and
// fptoui of an integer-valued float under 2^11. The host's own 16-bit
// conversion is not used: nothing in D3D fixes how it rounds, whether half
// denormals survive or which NaN comes out (f16_card, env.h, is for a card
// held against this form). On a = |x| bits:
// - normal halves: (a - 0x3800_0000 + 0xFFF + lsb) >> 13 (toward zero:
//   (a - 0x3800_0000) >> 13), an overflow to infinity (toward zero: to
//   0x7BFF, infinity itself kept);
// - below the smallest normal half (a < 0x3880_0000): fptoui(round(f)), f the
//   float whose bits are a + 0x0C00_0000 (|x| * 2^24 exactly), rounded as the
//   mode says; that integer is the half's bits;
// - NaN: the payload's top 10 bits, quieted;
// - the sign or'ed back.
// `exact`: `f` is a half already, and skips the rounding.
V Lower::f16_short(V f, bool rtz, bool exact) {
    const size_t c = cur;
    const V xv = as_int(f);
    auto k = [&](uint32_t v) { return s.m.i32(v); };
    if (f16_card()) {
        // The card's conversions: one rounds toward zero, the other to nearest
        // even. A NaN the card made itself gives the short form's bits in
        // both; any other keeps the console's.
        V h;
        if (rtz || exact) {
            h = s.op(c, "legacyF32ToF16", Attr::ReadNone, s.t.i32, 130, {f});
        } else {
            h = s.m.cast(c, Cast::FpTrunc, f, s.m.half_());
            h = s.m.cast(c, Cast::Bitcast, h, s.m.int_(16));
            h = s.m.cast(c, Cast::ZExt, h, s.t.i32);
            s.flags |= flags::HALVES;
        }
        if (s.m.worked_out(f)) return h;
        const V is_nan = s.m.cmp(c, pred::UNO, f, f);
        const V payload = s.m.bin(c, Bin::And, s.m.bin(c, Bin::LShr, xv, k(13)), k(0x3FF));
        const V sign = s.m.bin(c, Bin::And, s.m.bin(c, Bin::LShr, xv, k(16)), k(0x8000));
        const V nan = s.m.bin(c, Bin::Or, s.m.bin(c, Bin::Or, payload, k(0x7E00)), sign);
        return s.m.select(c, is_nan, nan, h);
    }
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

V Lower::bfe(V a, V off, V width, bool is_signed, bool wide) {
    const size_t c = cur;
    const V k31 = s.m.i32(31);
    const V k32 = s.m.i32(32);
    const V zero = s.m.i32(0);
    const V one = s.m.i32(1);
    const V ones = s.m.i32(UINT32_MAX);
    off = s.m.bin(c, Bin::And, off, k31);
    if (!amd_forms()) {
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

V Lower::size_of_all(const std::array<V, 3>& parts) {
    V sum = unary(6, parts[0]);
    for (size_t a = 1; a < 3; ++a) sum = s.m.bin(cur, Bin::Add, sum, unary(6, parts[a]));
    return sum;
}

V Lower::med3(V a, V b, V third) {
    const size_t c = cur;
    // Between two constants: the clamp, the lower one for a NaN. The steps
    // below give the same bits: both take the middle one of three values in
    // order. Where a constant is a zero that needs a host that orders zeros.
    const std::array<V, 3> of{a, b, third};
    for (size_t n = 0; n < 3; ++n) {
        const auto k0 = s.m.float_bits(of[(n + 1) % 3]), k1 = s.m.float_bits(of[(n + 2) % 3]);
        if (!k0 || !k1 || s.m.float_bits(of[n])) continue;
        const float f0 = std::bit_cast<float>(*k0), f1 = std::bit_cast<float>(*k1);
        if (std::isnan(f0) || std::isnan(f1)) continue;
        if (!host_orders_zeros() && (f0 == 0.0f || f1 == 0.0f)) continue;
        const bool up = f0 < f1 || (f0 == f1 && std::signbit(f0));
        const V lo = s.m.f32(up ? *k0 : *k1), hi = s.m.f32(up ? *k1 : *k0);
        return binary(36, binary(35, of[n], lo), hi);
    }
    const V lo = max_min(false, a, b);
    const V hi = max_min(true, a, b);
    const V t = max_min(false, hi, third);
    const V median = max_min(true, lo, t);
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

// The upper half of a 32 x 32-bit product, from the operation that gives both
// halves (IMul 41, UMul 42; the first result is the upper one). Not a 64-bit
// product shifted down: one driver takes the lower half of that form in
// `select(c, high + 1, high)`, the step a program's integer division ends
// with, where the factors are the same for the whole group.
V Lower::mul_hi(V a, V b, bool is_signed) {
    const size_t c = cur;
    const Ty i32t = s.t.i32;
    if (amd_forms()) {
        const Ty i64t = s.m.int_(64);
        const Cast wider = is_signed ? Cast::SExt : Cast::ZExt;
        const V la = s.m.cast(c, wider, a, i64t);
        const V lb = s.m.cast(c, wider, b, i64t);
        const V whole = s.m.bin(c, Bin::Mul, la, lb);
        const V upper = s.m.bin(c, Bin::LShr, whole, s.m.int_const(i64t, 32));
        s.flags |= flags::INT64;
        return s.m.cast(c, Cast::Trunc, upper, i32t);
    }
    const Ty two = s.m.named_struct("dx.types.twoi32", {i32t, i32t});
    const V both = s.op(c, "binaryWithTwoOuts.i32", Attr::ReadNone, two, is_signed ? 41 : 42, {a, b});
    return s.m.extract(c, both, 0);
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
