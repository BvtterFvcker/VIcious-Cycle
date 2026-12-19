// The console's legacy multiply (v_mul_legacy_f32, v_mac_legacy_f32,
// v_mad_legacy_f32: 0 times anything is +0, even an infinity or NaN) is
// written select(a == 0 || b == 0, +0, a * b) (lower_ops.cpp legacy_mul).
// Here each such select gives way to the plain a * b, or keeps one of its
// two tests, where the plain product is the same bits for every input of
// finite data:
//
// - a == 0's test goes when b cannot be an infinity or NaN (0 times a finite
//   number is a zero), and b == 0's when a cannot;
// - and when the zero that product gives cannot be -0 where the console gives
//   +0, or no later use tells -0 from +0.
//
// Finite data: what the program reads from constant buffers, buffers and
// textures, its inputs and system values are finite numbers. From them, a
// value is finite as far as its operations keep it so: a sum, product or
// multiply-add only where bounds on its operands (powers of two: constants,
// saturates, clamps, conversions from integers, sines) show it cannot reach
// an infinity; a division only by a number bounded away from zero; square
// root, logarithm and reciprocal square root only of numbers bounded at or
// above zero. A value of no such kind (a group memory read, a derivative,
// the bits of an integer sum...) counts as possibly infinite or NaN, and its
// multiplies keep their tests. The multiply-adds stay unfused: only the
// selects change.
//
// VICIOUS_PLAIN_MUL_WIDE (on unless 0 or off): sums, products and
// multiply-adds of finite numbers count as finite without a bound (picture
// data stays far from a float's limit), and so do derivatives. What can make
// an infinity or NaN of ordinary numbers still counts: a division, square
// root, logarithm or reciprocal square root of a number not shown safe, and
// values of no known kind. Its multiplies keep their tests. And -0 counts as
// +0 but where a use can show the difference (wide_use_ok). 0: only where
// bounds show it, as above.
//
// VICIOUS_PLAIN_MUL (on unless 0 or off; one of the translator's switches):
// 0 keeps every test as the console's rule writes it.
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>

#include "shader/emit/env.h"
#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {

constexpr uint64_t F32_EXP = 0x7F800000;
constexpr uint64_t F16_EXP = 0x7C00;
constexpr uint32_t DEPTH = 12;
constexpr float MIN_POSITIVE = std::numeric_limits<float>::min();

// DXIL operation codes read here.
namespace dx {
constexpr int64_t ATAN = 17, DERIV_FIRST = 83, DERIV_LAST = 86;
constexpr int64_t LOAD_INPUT = 4, FABS = 6, SATURATE = 7, COS = 12, SIN = 13, EXP = 21, FRC = 22, LOG = 23,
                  SQRT = 24, RSQRT = 25, ROUND_NE = 26, ROUND_Z = 29, FMAX = 35, FMIN = 36, FMAD = 46,
                  EVAL_CENTROID = 89, SAMPLE_INDEX = 90, COVERAGE = 91, WAVE_READ_AT = 117, WAVE_READ_FIRST = 118,
                  QUAD_READ_AT = 122, QUAD_OP = 123, F32_TO_F16 = 130, F16_TO_F32 = 131, ATTRIBUTE_AT_VERTEX = 137;
}  // namespace dx

// Reads of data the program takes as finite: CBufferLoadLegacy, the samples,
// TextureLoad, BufferLoad, the gathers, RawBufferLoad.
bool reads_data(int64_t code) {
    return code == 59 || (code >= 60 && code <= 66) || code == 68 || code == 73 || code == 74 || code == 139;
}

// The least power-of-two exponent e with |k| <= 2^e, for a finite k.
float pow2_ceil(float k) {
    const uint32_t bits = std::bit_cast<uint32_t>(k) & 0x7FFFFFFFu;
    if (bits == 0) return -126.0f;
    const int exp = int(bits >> 23) - 127;
    if (exp < -126) return -126.0f;
    return float(exp + ((bits & 0x7FFFFF) != 0 ? 1 : 0));
}

// The greatest power-of-two exponent e with |k| >= 2^e, for a normal k.
float pow2_floor(float k) { return float(int((std::bit_cast<uint32_t>(k) & 0x7FFFFFFFu) >> 23) - 127); }

// Subnormals flushed to zero, as the host's float operations do.
float ftz(float x) { return std::fabs(x) < MIN_POSITIVE ? 0.0f : x; }

struct Finite {
    bool bad32 = false;  // may be an infinity or NaN as an f32
    bool bad16 = false;  // its low 16 bits may be an infinity or NaN as an f16
};

// "No bound" in the bound caches, and "not worked out".
constexpr float NONE = std::numeric_limits<float>::infinity();

}  // namespace

// The pass's work on one module (module.h's friend).
struct PlainMuls {
    const std::vector<TypeDef>& types;
    const std::vector<std::pair<Ty, Const>>& consts;
    const std::vector<Func>& funcs;
    const std::vector<Inst>& insts;
    const Module& m;
    std::vector<Finite> st;
    bool with_st = false;
    // Bound caches by (instruction, depth): [0] joins with the finite facts,
    // [1] joins without them, [2] no joins and no facts; floor with the facts.
    std::vector<float> bound_memo[3], floor_memo;

    bool is_float(Ty t) const { return types[t.id].kind == TypeDef::Float; }

    std::optional<uint32_t> float_bits(V v) const {
        V cur = v;
        for (int n = 0; n < 4; ++n) {
            if (cur.kind == V::Const) {
                const auto& [ty, c] = consts[cur.i];
                const TypeDef& t = types[ty.id];
                if (t.kind == TypeDef::Float && c.kind == Const::Float) return uint32_t(c.x);
                if (t.kind == TypeDef::Int && t.n == 32 && c.kind == Const::Int) return uint32_t(c.x);
                return std::nullopt;
            }
            if (cur.kind != V::Inst) return std::nullopt;
            const Op& op = insts[cur.i].op;
            if (op.kind != Op::Cast || op.code != uint8_t(Cast::Bitcast)) return std::nullopt;
            cur = op.a;
        }
        return std::nullopt;
    }
    std::optional<float> float_k(V v) const {
        const auto b = float_bits(v);
        if (!b) return std::nullopt;
        return std::bit_cast<float>(*b);
    }
    std::optional<std::pair<uint32_t, uint64_t>> int_k(V v) const {
        if (v.kind != V::Const) return std::nullopt;
        const auto& [ty, c] = consts[v.i];
        const TypeDef& t = types[ty.id];
        if (c.kind != Const::Int || t.kind != TypeDef::Int) return std::nullopt;
        const uint64_t mask = t.n >= 64 ? ~uint64_t(0) : (uint64_t(1) << t.n) - 1;
        return std::pair{t.n, uint64_t(c.x) & mask};
    }
    std::optional<uint32_t> int_bits(V v) const {
        const TypeDef& t = types[m.type_of(v).id];
        if (t.kind == TypeDef::Int) return t.n;
        return std::nullopt;
    }
    // The operation code of a dx.op call.
    std::optional<int64_t> code_of(const Op& op) const {
        if (op.kind != Op::Call || op.args.empty() || !funcs[op.n].name.starts_with("dx.op.")) return std::nullopt;
        const auto k = int_k(op.args[0]);
        if (!k) return std::nullopt;
        return int64_t(k->second);
    }
    V strip(V v) const {
        while (v.kind == V::Inst) {
            const Op& op = insts[v.i].op;
            if (op.kind != Op::Cast || op.code != uint8_t(Cast::Bitcast)) break;
            v = op.a;
        }
        return v;
    }

    bool const_finite32(V v) const {
        if (const auto b = float_bits(v)) return (*b & F32_EXP) != F32_EXP;
        if (const auto k = int_k(v)) return k->first != 32 || (k->second & F32_EXP) != F32_EXP;
        return false;
    }
    bool const_finite16(V v) const {
        if (const auto k = int_k(v)) return (k->second & F16_EXP) != F16_EXP;
        if (const auto b = float_bits(v)) return (*b & F16_EXP) != F16_EXP;
        return false;
    }
    bool finite32(V v) const {
        if (v.kind == V::Inst) return v.i < st.size() && !st[v.i].bad32;
        if (v.kind == V::Const) return const_finite32(v);
        return false;
    }
    bool finite16(V v) const {
        if (v.kind == V::Inst) return v.i < st.size() && !st[v.i].bad16;
        if (v.kind == V::Const) return const_finite16(v);
        return false;
    }

    // A read of finite data, or an input (through bit casts).
    bool loaded(V v) const {
        v = strip(v);
        if (v.kind != V::Inst) return false;
        const Op& op = insts[v.i].op;
        if (op.kind == Op::Extract) {
            if (op.a.kind != V::Inst) return false;
            const auto code = code_of(insts[op.a.i].op);
            return code && reads_data(*code);
        }
        const auto code = code_of(op);
        return code && (*code == dx::LOAD_INPUT || *code == dx::ATTRIBUTE_AT_VERTEX);
    }

    // A power-of-two exponent e < 126 with |v| <= 2^e for every input (with
    // `facts`, for every input where the finite facts hold); nullopt if none
    // is shown within `depth` steps. `joins`: through phis and bit casts.
    std::optional<float> bound(V v, uint32_t depth, bool joins, bool facts) {
        if (const auto k = float_k(v)) {
            if (!std::isfinite(*k)) return std::nullopt;
            return pow2_ceil(*k);
        }
        if (v.kind != V::Inst || depth == 0) return std::nullopt;
        const size_t memo_kind = joins ? (facts ? 0 : 1) : 2;
        float& memo = bound_memo[memo_kind][size_t(v.i) * (DEPTH + 1) + depth];
        if (!std::isnan(memo)) return memo == NONE ? std::nullopt : std::optional<float>(memo);
        const auto got = bound_of(v, depth - 1, joins, facts);
        memo = got ? *got : NONE;
        return got;
    }

    std::optional<float> bound_of(V v, uint32_t depth, bool joins, bool facts) {
        const Inst& inst = insts[v.i];
        const Op& op = inst.op;
        auto of = [&](V x) { return bound(x, depth, joins, facts); };
        auto max2 = [&](V x, V y) -> std::optional<float> {
            const auto a = of(x);
            if (!a) return std::nullopt;
            const auto b = of(y);
            if (!b) return std::nullopt;
            return std::max(*a, *b);
        };
        auto held = [](float b) -> std::optional<float> {
            if (b < 126.0f) return b;
            return std::nullopt;
        };
        const bool fl = is_float(inst.ty);
        if (joins && !fl) {
            if (op.kind == Op::Phi && !op.incoming.empty()) {
                float most = -std::numeric_limits<float>::max();
                for (const auto& [x, _] : op.incoming) {
                    const auto b = of(x);
                    if (!b) return std::nullopt;
                    most = std::max(most, *b);
                }
                return most;
            }
            if (op.kind == Op::Cast && op.code == uint8_t(Cast::Bitcast) && is_float(m.type_of(op.a))) return of(op.a);
            if (op.kind == Op::Select) return max2(op.b, op.c);
            return std::nullopt;
        }
        if (joins) {
            if (op.kind == Op::Phi && !op.incoming.empty()) {
                float most = -std::numeric_limits<float>::max();
                for (const auto& [x, _] : op.incoming) {
                    const auto b = of(x);
                    if (!b) return std::nullopt;
                    most = std::max(most, *b);
                }
                return most;
            }
            if (op.kind == Op::Cast && op.code == uint8_t(Cast::Bitcast))
                if (const auto b = of(op.a)) return b;
        }
        switch (op.kind) {
        case Op::Cast:
            if (op.code == uint8_t(Cast::UiToFp) || op.code == uint8_t(Cast::SiToFp)) {
                const auto bits = int_bits(op.a);
                if (!bits) return std::nullopt;
                return float(*bits);
            }
            if (op.code == uint8_t(Cast::Bitcast) && op.a.kind == V::Inst) {
                const Op& in = insts[op.a.i].op;
                if (in.kind == Op::Cast && in.code == uint8_t(Cast::Bitcast) && m.type_of(in.a) == inst.ty)
                    return of(in.a);
            }
            return std::nullopt;
        case Op::Bin:
            if (!fl) return std::nullopt;
            if (op.code == uint8_t(Bin::Mul)) {
                const auto a = of(op.a);
                if (!a) return std::nullopt;
                const auto b = of(op.b);
                if (!b) return std::nullopt;
                return held(*a + *b);
            }
            if (op.code == uint8_t(Bin::Add) || op.code == uint8_t(Bin::Sub)) {
                const auto b = max2(op.a, op.b);
                if (!b) return std::nullopt;
                return held(*b + 1.0f);
            }
            if (op.code == uint8_t(Bin::SDiv) || op.code == uint8_t(Bin::UDiv)) {
                const auto ea = of(op.a);
                if (!ea) return std::nullopt;
                float eb;
                if (const auto k = float_k(op.b)) {
                    if (!std::isfinite(*k) || std::fabs(*k) < MIN_POSITIVE) return std::nullopt;
                    eb = pow2_floor(*k);
                } else if (facts) {
                    const auto f = floor(op.b, DEPTH);
                    if (!f || *f < MIN_POSITIVE) return std::nullopt;
                    eb = pow2_floor(*f);
                } else {
                    return std::nullopt;
                }
                return held(*ea - eb);
            }
            return std::nullopt;
        case Op::Select:
            return max2(op.b, op.c);
        case Op::Call: {
            const auto code = code_of(op);
            if (!code) return std::nullopt;
            const size_t n = op.args.size() - 1;
            const V x = n >= 1 ? op.args[1] : V{};
            switch (*code) {
            case dx::SATURATE:
                if (n == 1) return 0.0f;
                return std::nullopt;
            case dx::FABS:
                if (n == 1) return of(x);
                return std::nullopt;
            case dx::WAVE_READ_AT:
            case dx::WAVE_READ_FIRST:
            case dx::QUAD_READ_AT:
            case dx::QUAD_OP:
                if (n >= 1) return of(x);
                return std::nullopt;
            case dx::FRC:
            case dx::COS:
            case dx::SIN:
                if (n == 1 && (of(x) || (facts && finite32(x)))) return 0.0f;
                return std::nullopt;
            case dx::SQRT: {
                if (n != 1 || !facts || !finite32(x)) return std::nullopt;
                const auto f = floor(x, DEPTH);
                if (!f || *f < 0.0f) return std::nullopt;
                const auto e = of(x);
                return e ? std::max(std::ceil(*e * 0.5f), 0.0f) : 64.0f;
            }
            case dx::LOG:
            case dx::RSQRT: {
                if (n != 1 || !facts || !finite32(x)) return std::nullopt;
                const auto f = floor(x, DEPTH);
                if (!f || *f < MIN_POSITIVE) return std::nullopt;
                return *code == dx::LOG ? 7.0f : 63.0f;
            }
            case dx::F16_TO_F32:
                if (n == 1 && facts && finite16(x)) return 16.0f;
                return std::nullopt;
            case dx::FMAD: {
                if (n != 3) return std::nullopt;
                const auto a = of(op.args[1]);
                if (!a) return std::nullopt;
                const auto b = of(op.args[2]);
                if (!b) return std::nullopt;
                const auto c = of(op.args[3]);
                if (!c) return std::nullopt;
                return held(std::max(*a + *b, *c) + 1.0f);
            }
            case dx::FMAX:
            case dx::FMIN: {
                if (n != 2) return std::nullopt;
                const auto a = of(op.args[1]);
                const auto b = of(op.args[2]);
                if (a && b) return std::max(*a, *b);
                // A clamp: min(max(x, k1), k2) or max(min(x, k1), k2), both bounds constants.
                const int64_t other = *code == dx::FMAX ? dx::FMIN : dx::FMAX;
                V inner = op.args[1], k = op.args[2];
                if (!float_k(op.args[2])) std::swap(inner, k);
                if (!float_k(k)) return std::nullopt;
                const auto kb = of(k);
                if (!kb || inner.kind != V::Inst) return std::nullopt;
                const Op& in = insts[inner.i].op;
                const auto icode = code_of(in);
                if (!icode || *icode != other || in.args.size() != 3) return std::nullopt;
                V low{};
                bool found = false;
                for (size_t j = 1; j < in.args.size(); ++j)
                    if (float_k(in.args[j])) {
                        low = in.args[j];
                        found = true;
                        break;
                    }
                if (!found) return std::nullopt;
                const auto lb = of(low);
                if (!lb) return std::nullopt;
                return std::max(*kb, *lb);
            }
            default:
                if (*code >= dx::ROUND_NE && *code <= dx::ROUND_Z && n == 1) {
                    const auto e = of(x);
                    if (!e) return std::nullopt;
                    return held(std::max(*e, 0.0f));
                }
                return std::nullopt;
            }
        }
        default:
            return std::nullopt;
        }
    }

    // A lower bound of v under the finite facts (subnormals flushed), or nullopt.
    std::optional<float> floor(V v, uint32_t depth) {
        if (const auto k = float_k(v)) {
            if (!std::isfinite(*k)) return std::nullopt;
            return ftz(*k);
        }
        if (v.kind != V::Inst || depth == 0) return std::nullopt;
        float& memo = floor_memo[size_t(v.i) * (DEPTH + 1) + depth];
        if (!std::isnan(memo)) return memo == NONE ? std::nullopt : std::optional<float>(memo);
        const auto got = floor_of(v, depth - 1);
        memo = got ? *got : NONE;
        return got;
    }

    std::optional<float> floor_of(V v, uint32_t depth) {
        const Inst& inst = insts[v.i];
        const Op& op = inst.op;
        switch (op.kind) {
        case Op::Cast:
            if (op.code == uint8_t(Cast::Bitcast)) return floor(op.a, depth);
            return std::nullopt;
        case Op::Bin:
            if (!is_float(inst.ty)) return std::nullopt;
            if (op.code == uint8_t(Bin::Mul) && strip(op.a) == strip(op.b)) {
                if (finite32(op.a)) return 0.0f;
                return std::nullopt;
            }
            if (op.code == uint8_t(Bin::Add)) {
                const auto a = floor(op.a, depth);
                if (!a) return std::nullopt;
                const auto b = floor(op.b, depth);
                if (!b) return std::nullopt;
                const float sum = ftz(ftz(*a) + ftz(*b));
                if (!std::isfinite(sum)) return std::nullopt;
                return sum;
            }
            return std::nullopt;
        case Op::Call: {
            const auto code = code_of(op);
            if (!code) return std::nullopt;
            const size_t n = op.args.size() - 1;
            if (*code == dx::FMAX && n == 2) {
                V k = op.args[1], x = op.args[2];
                if (!float_k(k)) std::swap(k, x);
                const auto kv = float_k(k);
                if (!kv || !std::isfinite(*kv) || !finite32(x)) return std::nullopt;
                return ftz(*kv);
            }
            if ((*code == dx::FABS || *code == dx::SATURATE) && n == 1) {
                if (finite32(op.args[1])) return 0.0f;
                return std::nullopt;
            }
            if (*code == dx::FMAD && n == 3 && strip(op.args[1]) == strip(op.args[2])) {
                const auto c = floor(op.args[3], depth);
                if (!c) return std::nullopt;
                const float fc = ftz(*c);
                if (finite32(op.args[1]) && fc >= 0.0f) return fc;
                return std::nullopt;
            }
            return std::nullopt;
        }
        default:
            return std::nullopt;
        }
    }

    bool bounded_facts(V v) { return bound(v, DEPTH, true, true).has_value(); }
    // A sum, product or multiply-add of finite numbers stays finite.
    const bool wide = plain_mul_wide_on();
    bool stays(V v) { return wide || bounded_facts(v); }

    Finite eval(size_t i) {
        const Inst& inst = insts[i];
        const Op& op = inst.op;
        const bool fl = is_float(inst.ty);
        const Finite BAD{true, true};
        const V self = V::inst(uint32_t(i));
        auto bad32 = [&](V x) { return !finite32(x); };
        auto bad16 = [&](V x) { return !finite16(x); };
        switch (op.kind) {
        case Op::Cast:
            switch (Cast(op.code)) {
            case Cast::Bitcast:
                return {bad32(op.a), bad16(op.a)};
            case Cast::UiToFp:
            case Cast::SiToFp:
                return {false, true};
            case Cast::SExt: {
                const uint32_t src = int_bits(op.a).value_or(0);
                return {true, src >= 16 ? bad16(op.a) : true};
            }
            case Cast::ZExt: {
                const uint32_t src = int_bits(op.a).value_or(0);
                return {src > 16, src <= 10 ? false : (src >= 16 ? bad16(op.a) : true)};
            }
            case Cast::Trunc: {
                const auto dst = types[inst.ty.id].kind == TypeDef::Int ? types[inst.ty.id].n : 0;
                return {true, dst >= 16 ? bad16(op.a) : true};
            }
            default:
                return BAD;
            }
        case Op::Bin: {
            const Bin b = Bin(op.code);
            if (fl) {
                if (b == Bin::SDiv || b == Bin::UDiv) {
                    const auto k = float_k(op.b);
                    bool ge_one = k && std::isfinite(*k) && std::fabs(*k) >= 1.0f;
                    if (!ge_one) {
                        const auto f = floor(op.b, DEPTH);
                        ge_one = f && *f >= 1.0f;
                    }
                    bool nonzero = ge_one || (k && std::isfinite(*k) && std::fabs(*k) >= MIN_POSITIVE);
                    if (!nonzero) {
                        const auto f = floor(op.b, DEPTH);
                        nonzero = f && *f >= MIN_POSITIVE;
                    }
                    const bool no_overflow = ge_one || (nonzero && bounded_facts(self));
                    return {bad32(op.a) || !no_overflow, true};
                }
                if (b == Bin::Add || b == Bin::Sub) return {bad32(op.a) || bad32(op.b) || !stays(self), true};
                if (b == Bin::Mul) {
                    bool no_overflow = stays(self);
                    if (!no_overflow) {
                        const auto ea = bound(op.a, DEPTH, true, true);
                        no_overflow = ea && *ea <= 0.0f;
                    }
                    if (!no_overflow) {
                        const auto eb = bound(op.b, DEPTH, true, true);
                        no_overflow = eb && *eb <= 0.0f;
                    }
                    return {bad32(op.a) || bad32(op.b) || !no_overflow, true};
                }
                return BAD;
            }
            const auto ka = int_k(op.a), kb = int_k(op.b);
            if (b == Bin::And) {
                bool n32, n16;
                if (kb && kb->first == 32 && (kb->second & F32_EXP) != F32_EXP) n32 = false;
                else if (ka && ka->first == 32 && (ka->second & F32_EXP) != F32_EXP) n32 = false;
                else if (kb) n32 = bad32(op.a);
                else if (ka) n32 = bad32(op.b);
                else n32 = bad32(op.a) && bad32(op.b);
                if (kb && (kb->second & F16_EXP) != F16_EXP) n16 = false;
                else if (ka && (ka->second & F16_EXP) != F16_EXP) n16 = false;
                else if (kb) n16 = bad16(op.a);
                else if (ka) n16 = bad16(op.b);
                else n16 = bad16(op.a) && bad16(op.b);
                return {n32, n16};
            }
            if (b == Bin::Or || b == Bin::Xor) {
                bool n32 = true, n16 = true;
                if (kb && (kb->second & F32_EXP) == 0) n32 = bad32(op.a);
                else if (ka && (ka->second & F32_EXP) == 0) n32 = bad32(op.b);
                if (kb && (kb->second & F16_EXP) == 0) n16 = bad16(op.a);
                else if (ka && (ka->second & F16_EXP) == 0) n16 = bad16(op.b);
                return {n32, n16};
            }
            if (b == Bin::LShr) {
                // The high half of a finite packed word read (`word >> 16`).
                const bool high = kb && kb->second == 16 && loaded(op.a);
                return {true, !high};
            }
            return BAD;
        }
        case Op::Select:
            return {bad32(op.b) || bad32(op.c), bad16(op.b) || bad16(op.c)};
        case Op::Phi: {
            if (op.incoming.empty()) return BAD;
            Finite f{};
            for (const auto& [x, _] : op.incoming) {
                f.bad32 |= bad32(x);
                f.bad16 |= bad16(x);
            }
            return f;
        }
        case Op::Extract: {
            if (op.a.kind != V::Inst) return BAD;
            const auto code = code_of(insts[op.a.i].op);
            if (code && reads_data(*code)) return {false, false};
            return BAD;
        }
        case Op::Call: {
            const auto code = code_of(op);
            if (!code) return BAD;
            const size_t n = op.args.size() - 1;
            const V x = n >= 1 ? op.args[1] : V{};
            switch (*code) {
            case dx::LOAD_INPUT:
            case dx::ATTRIBUTE_AT_VERTEX:
            case dx::EVAL_CENTROID:
            case dx::SAMPLE_INDEX:
            case dx::COVERAGE:
                return {false, false};
            case dx::WAVE_READ_AT:
            case dx::WAVE_READ_FIRST:
            case dx::QUAD_READ_AT:
            case dx::QUAD_OP:
                if (n >= 1) return {bad32(x), bad16(x)};
                return BAD;
            case dx::SATURATE:
                if (n == 1) return {false, true};
                return BAD;
            case dx::FMAX:
            case dx::FMIN:
                if (n != 2) return BAD;
                if (bound(self, 2, false, false)) return {false, true};
                return {bad32(op.args[1]) || bad32(op.args[2]), true};
            case dx::FABS:
            case dx::FRC:
            case dx::COS:
            case dx::SIN:
                if (n == 1) return {bad32(x), true};
                return BAD;
            case dx::FMAD:
                if (n != 3) return BAD;
                return {bad32(op.args[1]) || bad32(op.args[2]) || bad32(op.args[3]) || !stays(self), true};
            case dx::SQRT: {
                if (n != 1) return BAD;
                const auto f = floor(x, DEPTH);
                return {bad32(x) || !(f && *f >= 0.0f), true};
            }
            case dx::LOG:
            case dx::RSQRT: {
                if (n != 1) return BAD;
                const auto f = floor(x, DEPTH);
                return {bad32(x) || !(f && *f >= MIN_POSITIVE), true};
            }
            case dx::F32_TO_F16: {
                if (n != 1) return BAD;
                const auto e = bound(x, DEPTH, true, true);
                return {true, !(e && *e <= 15.0f)};
            }
            case dx::F16_TO_F32:
                if (n == 1) return {bad16(x), true};
                return BAD;
            default:
                if (*code >= dx::ROUND_NE && *code <= dx::ROUND_Z && n == 1) return {bad32(x), true};
                if (wide && *code >= dx::DERIV_FIRST && *code <= dx::DERIV_LAST && n == 1) return {bad32(x), true};
                return BAD;
            }
        }
        default:
            return BAD;
        }
    }

    // Every value starts finite and turns possibly infinite while its
    // operations say so, until nothing changes.
    void finite_facts() {
        st.assign(insts.size(), Finite{});
        for (;;) {
            for (auto& memo : bound_memo) std::fill(memo.begin(), memo.end(), std::numeric_limits<float>::quiet_NaN());
            std::fill(floor_memo.begin(), floor_memo.end(), std::numeric_limits<float>::quiet_NaN());
            bool changed = false;
            for (size_t i = 0; i < insts.size(); ++i) {
                const Finite next = eval(i);
                if ((!st[i].bad32 && next.bad32) || (!st[i].bad16 && next.bad16)) {
                    st[i].bad32 |= next.bad32;
                    st[i].bad16 |= next.bad16;
                    changed = true;
                }
            }
            if (!changed) break;
        }
        for (auto& memo : bound_memo) std::fill(memo.begin(), memo.end(), std::numeric_limits<float>::quiet_NaN());
        std::fill(floor_memo.begin(), floor_memo.end(), std::numeric_limits<float>::quiet_NaN());
    }

    // Per value: never -0 (no_nz), and never below +0 nor -0 nor NaN (nonneg).
    std::vector<bool> no_nz, nonneg;

    std::optional<std::pair<bool, bool>> const_signs(V v) const {
        const auto b = float_bits(v);
        if (!b) return std::nullopt;
        const float x = std::bit_cast<float>(*b);
        if (std::isnan(x)) return std::pair{true, false};
        const bool nz = *b != 0x80000000u && !(x < 0.0f && x > -MIN_POSITIVE);
        return std::pair{nz, nz && x >= 0.0f};
    }
    bool get_nz(V v) const {
        if (v.kind == V::Inst) return no_nz[v.i];
        if (v.kind == V::Const) {
            const auto s = const_signs(v);
            return s && s->first;
        }
        return false;
    }
    bool get_nn(V v) const {
        if (v.kind == V::Inst) return nonneg[v.i];
        if (v.kind == V::Const) {
            const auto s = const_signs(v);
            return s && s->second;
        }
        return false;
    }
    bool positive_normal(V v) {
        const auto k = float_k(v);
        if (k && std::isfinite(*k) && *k >= MIN_POSITIVE) return true;
        const auto f = floor(v, DEPTH);
        return f && *f >= MIN_POSITIVE;
    }

    void sign_facts() {
        const size_t n = insts.size();
        no_nz.assign(n, false);
        nonneg.assign(n, false);
        for (;;) {
            bool changed = false;
            for (size_t i = 0; i < n; ++i) {
                const Inst& inst = insts[i];
                const Op& op = inst.op;
                const bool fl = is_float(inst.ty);
                bool nz = false, nn = false;
                if (op.kind == Op::Cast && op.code == uint8_t(Cast::UiToFp)) {
                    nz = nn = true;
                } else if (op.kind == Op::Cast && op.code == uint8_t(Cast::SiToFp)) {
                    nz = true;
                } else if (op.kind == Op::Cast && op.code == uint8_t(Cast::Bitcast)) {
                    nz = get_nz(op.a);
                    nn = get_nn(op.a);
                } else if (op.kind == Op::Bin && fl && op.code == uint8_t(Bin::Add)) {
                    // Opposite-sign tiny numbers can cancel to a negative subnormal, flushed to -0.
                    nn = nz = get_nn(op.a) && get_nn(op.b);
                } else if (op.kind == Op::Bin && fl && op.code == uint8_t(Bin::Mul)) {
                    if (strip(op.a) == strip(op.b) && finite32(op.a))
                        nz = nn = true;
                    else
                        nz = nn = get_nn(op.a) && get_nn(op.b) && finite32(op.a) && finite32(op.b);
                } else if (op.kind == Op::Select) {
                    nz = get_nz(op.b) && get_nz(op.c);
                    nn = get_nn(op.b) && get_nn(op.c);
                } else if (op.kind == Op::Call) {
                    const auto code = code_of(op);
                    const size_t k = op.args.size() - 1;
                    if (code && *code == dx::FABS && k == 1) {
                        nz = true;
                        nn = finite32(op.args[1]);
                    } else if (code && *code == dx::EXP && k == 1) {
                        nz = nn = finite32(op.args[1]);
                    } else if (code && *code == dx::FMAX && k == 2) {
                        // fmax(-0, +0) may be either zero.
                        const V a = op.args[1], b = op.args[2];
                        const bool pos = positive_normal(a) || positive_normal(b);
                        nz = pos || (get_nz(a) && get_nz(b));
                        nn = pos || (get_nn(a) && get_nn(b)) || (get_nn(a) && get_nz(b)) || (get_nn(b) && get_nz(a));
                    }
                    // (A saturate of -0 may stay -0: no facts from it.)
                }
                if ((nz && !no_nz[i]) || (nn && !nonneg[i])) {
                    no_nz[i] = no_nz[i] || nz;
                    nonneg[i] = nonneg[i] || nn;
                    changed = true;
                }
            }
            if (!changed) break;
        }
    }

    bool nonzero_normal_const(V v) const {
        const auto k = float_k(v);
        return k && std::isfinite(*k) && std::fabs(*k) >= MIN_POSITIVE;
    }

    bool is_void(Ty ty) const { return types[ty.id].kind == TypeDef::Void; }

    // VICIOUS_PLAIN_MUL_WIDE: whether a use of t takes -0 as it takes +0, as
    // numbers are compared. What tells them apart is a zero divided by (its
    // infinity's sign), a reciprocal square root, an arc tangent, and
    // arithmetic or a comparison on the number's bits. Written out, they are
    // the same number.
    bool wide_use_ok(const Op& op, bool fl, bool j_ins, bool no_result, V t) const {
        switch (op.kind) {
        case Op::Cmp:
            return op.code <= pred::TRUE_;
        case Op::Store:
            return true;
        case Op::Cast:
            return op.code == uint8_t(Cast::FpToSi) || op.code == uint8_t(Cast::FpToUi) ||
                   (op.code == uint8_t(Cast::Bitcast) && j_ins);
        case Op::Bin: {
            if (fl) {
                if (op.code == uint8_t(Bin::SDiv) || op.code == uint8_t(Bin::UDiv)) return op.b != t && j_ins;
                if (op.code == uint8_t(Bin::Add)) {
                    if (op.a == t && op.b != t && get_nz(op.b)) return true;
                    if (op.b == t && op.a != t && get_nz(op.a)) return true;
                }
                return j_ins;
            }
            // A mask that drops the sign; or the bits handed on whole but for it.
            const auto k = int_k(op.a == t ? op.b : op.a);
            if (!k || k->first != 32) return false;
            if (op.code == uint8_t(Bin::And) && (k->second & 0x80000000u) == 0) return true;
            return op.code == uint8_t(Bin::Xor) && k->second == 0x80000000u && j_ins;
        }
        case Op::Select:
        case Op::Phi:
            return op.a != t && j_ins;
        case Op::Call: {
            const auto code = code_of(op);
            if (!code) return false;
            if (*code == dx::RSQRT || *code == dx::ATAN) return false;
            if (*code == dx::FABS || *code == dx::COS || *code == dx::EXP) return true;
            return no_result || reads_data(*code) || j_ins;
        }
        default:
            return false;
        }
    }

    // Per value: true where -0 in place of +0 changes nothing any use of it
    // ends in (worked back from the uses; a value with no use, or a branch's
    // condition, counts as telling them apart).
    std::vector<bool> insensitive(const std::vector<Block>& blocks, const std::vector<bool>& reached) {
        const size_t n = insts.size();
        std::vector<bool> used(n, false), ins(n, true);
        for (size_t b = 0; b < blocks.size(); ++b) {
            if (!reached[b]) continue;
            const Block& blk = blocks[b];
            auto mark = [&](V v) {
                if (v.kind == V::Inst) used[v.i] = true;
            };
            for (uint32_t p : blk.phis) for_each_operand(insts[p].op, mark);
            for (uint32_t j : blk.body) for_each_operand(insts[j].op, mark);
            if (blk.term && blk.term->kind == Term::CondBr && blk.term->cond.kind == V::Inst) {
                used[blk.term->cond.i] = true;
                ins[blk.term->cond.i] = false;
            }
        }
        for (size_t i = 0; i < n; ++i)
            if (!used[i]) ins[i] = false;
        for (;;) {
            bool changed = false;
            for (size_t b = 0; b < blocks.size(); ++b) {
                if (!reached[b]) continue;
                const Block& blk = blocks[b];
                for (uint32_t p : blk.phis) {
                    if (ins[p]) continue;
                    for_each_operand(insts[p].op, [&](V v) {
                        if (v.kind == V::Inst && ins[v.i]) {
                            ins[v.i] = false;
                            changed = true;
                        }
                    });
                }
                for (uint32_t j : blk.body) {
                    const Op& op = insts[j].op;
                    const bool fl = is_float(insts[j].ty);
                    const bool j_ins = ins[j];
                    auto use_ok = [&](uint32_t target) -> bool {
                        const V t = V::inst(target);
                        if (wide) return wide_use_ok(op, fl, j_ins, is_void(insts[j].ty), t);
                        switch (op.kind) {
                        case Op::Cmp:
                            return op.code <= pred::TRUE_;
                        case Op::Cast:
                            return op.code == uint8_t(Cast::FpToSi) || op.code == uint8_t(Cast::FpToUi);
                        case Op::Bin: {
                            if (!fl) return false;
                            if (op.code == uint8_t(Bin::Add)) {
                                if (j_ins) return true;
                                if (op.a == t && op.b != t) return get_nz(op.b);
                                if (op.b == t && op.a != t) return get_nz(op.a);
                                return false;
                            }
                            if (op.code == uint8_t(Bin::Sub)) {
                                if (j_ins) return true;
                                if (op.a == t && op.b != t) return nonzero_normal_const(op.b);
                                if (op.b == t && op.a != t) return get_nz(op.a);
                                return false;
                            }
                            if (op.code == uint8_t(Bin::Mul)) return j_ins;
                            return false;
                        }
                        case Op::Select:
                            return op.a != t && (op.b == t || op.c == t) && j_ins;
                        case Op::Call: {
                            const auto code = code_of(op);
                            if (!code) return false;
                            const size_t k = op.args.size() - 1;
                            // Identical results for -0 and +0.
                            if ((*code == dx::FABS || *code == dx::COS || *code == dx::EXP) && k == 1)
                                return op.args[1] == t;
                            // -0 to -0, +0 to +0 (a saturate may keep -0).
                            if ((*code == dx::SIN || *code == dx::SQRT || *code == dx::SATURATE ||
                                 (*code >= dx::ROUND_NE && *code <= dx::ROUND_Z)) &&
                                k == 1)
                                return op.args[1] == t && j_ins;
                            if ((*code == dx::FMAX || *code == dx::FMIN) && k == 2) {
                                if (j_ins) return true;
                                std::optional<V> other;
                                if (op.args[1] == t && op.args[2] != t) other = op.args[2];
                                else if (op.args[2] == t && op.args[1] != t) other = op.args[1];
                                if (!other) return false;
                                const auto kv = float_k(*other);
                                if (!kv || !std::isfinite(*kv)) return false;
                                return *code == dx::FMAX ? *kv >= MIN_POSITIVE : *kv <= -MIN_POSITIVE;
                            }
                            if (*code == dx::FMAD && k == 3) {
                                if (j_ins) return true;
                                return (op.args[1] == t || op.args[2] == t) && op.args[3] != t && get_nz(op.args[3]);
                            }
                            return false;
                        }
                        default:
                            return false;
                        }
                    };
                    for_each_operand(op, [&](V v) {
                        if (v.kind == V::Inst && ins[v.i] && !use_ok(v.i)) {
                            ins[v.i] = false;
                            changed = true;
                        }
                    });
                }
            }
            if (!changed) break;
        }
        return ins;
    }
};

namespace {
std::atomic<uint64_t> g_sites{0}, g_dropped{0}, g_narrowed{0};
}  // namespace

std::array<uint64_t, 3> plain_mul_counts() {
    return {g_sites.load(std::memory_order_relaxed), g_dropped.load(std::memory_order_relaxed),
            g_narrowed.load(std::memory_order_relaxed)};
}

bool Module::plain_muls() {
    if (blocks_.empty()) return false;
    // The legacy multiplies: select(a == 0 || b == 0, +0, a * b), or with one test.
    struct Site {
        uint32_t i;
        V a, b;
        V cmp_a{}, cmp_b{};
        int tests;  // 2: both; 1: a's alone; -1: b's alone
    };
    PlainMuls p{types_, consts_, funcs_, insts_, *this, {}, false, {}, {}};
    auto oeq_zero = [&](V v) -> std::optional<V> {
        if (v.kind != V::Inst) return std::nullopt;
        const Op& op = insts_[v.i].op;
        if (op.kind != Op::Cmp || op.code != pred::OEQ) return std::nullopt;
        auto zero = [&](V x) {
            const auto k = p.float_k(x);
            return k && *k == 0.0f;
        };
        if (zero(op.b)) return op.a;
        if (zero(op.a)) return op.b;
        return std::nullopt;
    };
    const std::vector<bool> live_blocks = reached();
    std::vector<Site> sites;
    for (size_t b = 0; b < blocks_.size(); ++b) {
        if (!live_blocks[b]) continue;
        for (uint32_t i : blocks_[b].body) {
            const Op& op = insts_[i].op;
            if (op.kind != Op::Select || !p.is_float(insts_[i].ty)) continue;
            if (p.float_bits(op.b) != std::optional<uint32_t>(0u)) continue;
            if (op.c.kind != V::Inst) continue;
            const Op& mul = insts_[op.c.i].op;
            if (mul.kind != Op::Bin || mul.code != uint8_t(Bin::Mul) || !p.is_float(insts_[op.c.i].ty)) continue;
            const V a = mul.a, bb = mul.b;
            Site s{i, a, bb};
            if (const auto x = oeq_zero(op.a)) {
                if (*x == a) s.tests = 1;
                else if (*x == bb) s.tests = -1;
                else continue;
            } else if (op.a.kind == V::Inst && insts_[op.a.i].op.kind == Op::Bin &&
                       insts_[op.a.i].op.code == uint8_t(Bin::Or)) {
                const V c1 = insts_[op.a.i].op.a, c2 = insts_[op.a.i].op.b;
                const auto x1 = oeq_zero(c1), x2 = oeq_zero(c2);
                if (!x1 || !x2) continue;
                if (*x1 == a && *x2 == bb) {
                    s.cmp_a = c1;
                    s.cmp_b = c2;
                } else if (*x1 == bb && *x2 == a) {
                    s.cmp_a = c2;
                    s.cmp_b = c1;
                } else {
                    continue;
                }
                s.tests = 2;
            } else {
                continue;
            }
            sites.push_back(s);
        }
    }
    g_sites.fetch_add(sites.size(), std::memory_order_relaxed);
    if (sites.empty()) return false;

    const size_t memo = insts_.size() * (DEPTH + 1);
    for (auto& m : p.bound_memo) m.assign(memo, std::numeric_limits<float>::quiet_NaN());
    p.floor_memo.assign(memo, std::numeric_limits<float>::quiet_NaN());
    p.finite_facts();
    p.sign_facts();
    const std::vector<bool> ins = p.insensitive(blocks_, live_blocks);

    std::vector<std::optional<V>> repl(insts_.size());
    uint64_t dropped = 0, narrowed = 0;
    for (const Site& s : sites) {
        const bool fa = p.bound(s.a, DEPTH, true, false).has_value() || p.finite32(s.a);
        const bool fb = p.bound(s.b, DEPTH, true, false).has_value() || p.finite32(s.b);
        const bool nz_ok = ins[s.i];
        // Without a == 0's test a zero a gives a * b: +0 unless it can be -0 that a use tells apart.
        const bool a_safe = nz_ok || p.nonzero_normal_const(s.a) || (p.get_nz(s.a) && p.get_nn(s.b));
        const bool b_safe = nz_ok || p.nonzero_normal_const(s.b) || (p.get_nz(s.b) && p.get_nn(s.a));
        const bool drop_a = fb && a_safe;
        const bool drop_b = fa && b_safe;
        Op& op = insts_[s.i].op;
        if (s.tests == 2) {
            if (drop_a && drop_b) {
                repl[s.i] = op.c;
                ++dropped;
            } else if (drop_b) {
                op.a = s.cmp_a;
                ++narrowed;
            } else if (drop_a) {
                op.a = s.cmp_b;
                ++narrowed;
            }
        } else if (s.tests == 1 ? drop_a : drop_b) {
            repl[s.i] = op.c;
            ++dropped;
        }
    }
    g_dropped.fetch_add(dropped, std::memory_order_relaxed);
    g_narrowed.fetch_add(narrowed, std::memory_order_relaxed);
    if (dropped == 0) return narrowed != 0;
    auto resolve = [&](V v) {
        while (v.kind == V::Inst && repl[v.i]) v = *repl[v.i];
        return v;
    };
    for (Block& blk : blocks_) {
        for (uint32_t ph : blk.phis) map_operands(insts_[ph].op, resolve);
        for (uint32_t j : blk.body) map_operands(insts_[j].op, resolve);
        if (blk.term && blk.term->kind == Term::CondBr) blk.term->cond = resolve(blk.term->cond);
        std::erase_if(blk.body, [&](uint32_t j) { return repl[j].has_value(); });
    }
    return true;
}

}  // namespace vicious::shader::emit
