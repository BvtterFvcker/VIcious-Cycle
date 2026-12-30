// The console's legacy multiply (v_mul_legacy_f32, v_mac_legacy_f32,
// v_mad_legacy_f32: 0 times anything is +0, even an infinity or NaN) is
// written select(a == 0 || b == 0, +0, a * b) (lower_ops.cpp legacy_mul).
// Here each such select gives way to the plain a * b, or keeps one of its
// two tests, where the plain product is the same number:
//
// - a == 0's test goes when b cannot be an infinity or NaN (0 times a finite
//   number is a zero), and b == 0's when a cannot;
// - and when the zero that product gives cannot be -0 where the console gives
//   +0, or no later use tells -0 from +0.
//
// What the program reads (constants, buffers, textures, group memory) and its
// inputs are taken as finite numbers, as are the sums, products and
// multiply-adds of finite numbers. What can make an infinity or a NaN out of
// them is not, unless its operand is bounded away from where it does: a
// division and a reciprocal square root by zero, a logarithm of zero, a square
// root of a negative number, an exponential of a large one. A multiply by one
// of those keeps its test: 0 times it is what the console's rule is there for.
// The multiply-adds stay unfused.
//
// On the same facts three more forms are written shorter:
//
// - a fraction held below one (v_fract_f32), select(f >= 1, k, f), is the
//   lesser of the two;
// - a NaN's own path through the conversion to a half goes where the number is
//   finite;
// - a colour on its way out (nan_scrub_colour) is let through where it cannot
//   pass 32,768 for any input at all, NaN included, and where it cannot be
//   below zero is held by a maximum and a minimum, which make 0 of a NaN too.
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {

constexpr uint64_t F32_EXP = 0x7F800000;
constexpr uint64_t F16_EXP = 0x7C00;
constexpr uint32_t DEPTH = 12;
constexpr float MIN_POSITIVE = std::numeric_limits<float>::min();
// A divisor no closer to zero than this leaves a finite number finite.
constexpr float NOT_NEAR_ZERO = 1e-12f;
// 65,024, what nan_scrub_colour holds a picture's colours at.
constexpr uint32_t LARGEST_COLOUR = 0x477E0000;

// DXIL operation codes read here.
namespace dx {
constexpr int64_t LOAD_INPUT = 4, STORE_OUTPUT = 5, FABS = 6, SATURATE = 7, IS_NAN = 8, IS_FINITE = 10, COS = 12, SIN = 13, EXP = 21, FRC = 22, LOG = 23,
                  SQRT = 24, RSQRT = 25, ROUND_NE = 26, ROUND_Z = 29, FMAX = 35, FMIN = 36, FMAD = 46,
                  DOT2 = 54, DOT4 = 56, SAMPLE = 60, SAMPLE_CMP_ZERO = 65, TEXTURE_LOAD = 66, TEXTURE_STORE = 67,
                  BUFFER_STORE = 69, GATHER = 73, GATHER_CMP = 74, DERIV_FIRST = 83, DERIV_LAST = 86,
                  EVAL_FIRST = 87, EVAL_LAST = 89, WAVE_OP = 119, ATTRIBUTE_AT_VERTEX = 137, RAW_BUFFER_STORE = 140,
                  STORE_VERTEX = 171, STORE_PRIMITIVE = 172, SAMPLE_CMP_LEVEL = 224,
                  WAVE_READ_AT = 117, WAVE_READ_FIRST = 118, QUAD_READ_AT = 122, QUAD_OP = 123, F32_TO_F16 = 130,
                  F16_TO_F32 = 131;
}  // namespace dx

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

// "No bound" and "not worked out" in the bounds' memory.
constexpr float NONE = std::numeric_limits<float>::infinity();
constexpr float UNASKED = std::numeric_limits<float>::quiet_NaN();

// Bounds worked out, by value and depth: a row for each value asked for.
class Bounds {
public:
    explicit Bounds(size_t values) : row_(values, 0) {}
    size_t at(uint32_t value, uint32_t depth) {
        uint32_t& row = row_[value];
        if (row == 0) {
            asked_.push_back(value);
            row = uint32_t(asked_.size());
            known_.resize(known_.size() + DEPTH + 1, UNASKED);
        }
        return size_t(row - 1) * (DEPTH + 1) + depth;
    }
    float& operator[](size_t k) { return known_[k]; }
    void clear() {
        for (const uint32_t value : asked_) row_[value] = 0;
        asked_.clear();
        known_.clear();
    }

private:
    std::vector<uint32_t> row_, asked_;
    std::vector<float> known_;
};

}  // namespace

// The pass's work on one module (module.h's friend).
struct PlainMuls {
    const std::vector<TypeDef>& types;
    const std::vector<std::pair<Ty, Const>>& consts;
    const std::vector<Func>& funcs;
    const std::vector<Inst>& insts;
    const Module& m;
    std::vector<Finite> st;
    // [0] joins with the finite facts, [1] joins without them, [2] no joins
    // and no facts; the floor with the facts.
    Bounds bounds[3], floors;
    // The operations in the order the program runs them, then those of blocks
    // it never reaches, and how many it reaches.
    std::vector<uint32_t> order;
    size_t reached = 0;
    // The values the reached ones or a branch read, and those a branch reads.
    std::vector<bool> used, asked_by_branch;
    // An operation reads a value of a later one: a loop. Without one, a walk
    // in order settles what follows from operands, and a walk back what
    // follows from uses.
    bool turns = false;

    explicit PlainMuls(const Module& of)
        : types(of.types_), consts(of.consts_), funcs(of.funcs_), insts(of.insts_), m(of),
          bounds{Bounds(insts.size()), Bounds(insts.size()), Bounds(insts.size())}, floors(insts.size()),
          used(insts.size(), false), asked_by_branch(insts.size(), false) {
        const auto& blocks = of.blocks_;
        std::vector<bool> seen(blocks.size(), false);
        const auto place = [&](size_t b) {
            seen[b] = true;
            order.insert(order.end(), blocks[b].phis.begin(), blocks[b].phis.end());
            order.insert(order.end(), blocks[b].body.begin(), blocks[b].body.end());
        };
        for (const size_t b : of.in_order()) {
            place(b);
            const auto& term = blocks[b].term;
            if (term && term->kind == Term::CondBr && term->cond.kind == V::Inst)
                used[term->cond.i] = asked_by_branch[term->cond.i] = true;
        }
        reached = order.size();
        for (size_t b = 0; b < blocks.size(); ++b)
            if (!seen[b]) place(b);
        std::vector<uint32_t> place_of(insts.size(), UINT32_MAX);
        for (size_t k = 0; k < order.size(); ++k) place_of[order[k]] = uint32_t(k);
        for (size_t k = 0; k < order.size(); ++k)
            for_each_operand(insts[order[k]].op, [&](V v) {
                if (v.kind != V::Inst) return;
                turns |= place_of[v.i] >= k;
                if (k < reached) used[v.i] = true;
            });
    }

    bool is_float(Ty t) const { return types[t.id].kind == TypeDef::Float; }

    std::optional<uint32_t> float_bits(V v) const { return float_bits(m, v); }
    static std::optional<uint32_t> float_bits(const Module& m, V v) {
        V cur = v;
        for (int n = 0; n < 4; ++n) {
            if (cur.kind == V::Const) {
                const auto& [ty, c] = m.consts_[cur.i];
                const TypeDef& t = m.types_[ty.id];
                if (t.kind == TypeDef::Float && c.kind == Const::Float) return uint32_t(c.x);
                if (t.kind == TypeDef::Int && t.n == 32 && c.kind == Const::Int) return uint32_t(c.x);
                return std::nullopt;
            }
            if (cur.kind != V::Inst) return std::nullopt;
            const Op& op = m.insts_[cur.i].op;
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
    // The operation code of a dx.op call. A call of a function an earlier
    // clean-up dropped (in no block, its number past the list) has none.
    std::optional<int64_t> code_of(const Op& op) const {
        if (op.kind != Op::Call || op.args.empty() || op.n >= funcs.size() ||
            !funcs[op.n].name.starts_with("dx.op."))
            return std::nullopt;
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

    // A power-of-two exponent e < 126 with |v| <= 2^e for every input (with
    // `facts`, for every input where the finite facts hold); nullopt if none
    // is shown within `depth` steps. `joins`: through phis and bit casts.
    std::optional<float> bound(V v, uint32_t depth, bool joins, bool facts) {
        if (const auto k = float_k(v)) {
            if (!std::isfinite(*k)) return std::nullopt;
            return pow2_ceil(*k);
        }
        if (v.kind != V::Inst || depth == 0) return std::nullopt;
        Bounds& known = bounds[joins ? (facts ? 0 : 1) : 2];
        const size_t at = known.at(v.i, depth);
        if (const float k = known[at]; !std::isnan(k)) return k == NONE ? std::nullopt : std::optional<float>(k);
        const auto got = bound_of(v, depth - 1, joins, facts);
        known[at] = got ? *got : NONE;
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
        if (joins && op.kind == Op::Phi && !op.incoming.empty()) {
            float most = -std::numeric_limits<float>::max();
            for (const auto& [x, _] : op.incoming) {
                const auto b = of(x);
                if (!b) return std::nullopt;
                most = std::max(most, *b);
            }
            return most;
        }
        if (joins && !fl) {
            if (op.kind == Op::Cast && op.code == uint8_t(Cast::Bitcast) && is_float(m.type_of(op.a))) return of(op.a);
            if (op.kind == Op::Select) return max2(op.b, op.c);
            return std::nullopt;
        }
        if (joins) {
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
        const size_t at = floors.at(v.i, depth);
        if (const float k = floors[at]; !std::isnan(k)) return k == NONE ? std::nullopt : std::optional<float>(k);
        const auto got = floor_of(v, depth - 1);
        floors[at] = got ? *got : NONE;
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

    // Whether v is a word the program read, its bits as they came.
    bool was_read(V v) const {
        v = strip(v);
        if (v.kind != V::Inst) return false;
        const Op& op = insts[v.i].op;
        return op.kind == Op::Extract || op.kind == Op::Load;
    }

    bool bounded_facts(V v) { return bound(v, DEPTH, true, true).has_value(); }

    Finite eval(size_t i) {
        const Inst& inst = insts[i];
        const Op& op = inst.op;
        const bool fl = is_float(inst.ty);
        const Finite BAD{true, true}, READ{false, false};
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
                    // (a divisor away from zero, or so far from it as the bounds say is enough)
                    float away = k && std::isfinite(*k) ? std::fabs(*k) : 0.0f;
                    if (away < MIN_POSITIVE)
                        if (const auto f = floor(op.b, DEPTH)) away = *f;
                    const bool no_overflow =
                        ge_one || away >= NOT_NEAR_ZERO || (away >= MIN_POSITIVE && bounded_facts(self));
                    return {bad32(op.a) || !no_overflow, true};
                }
                if (b == Bin::Add || b == Bin::Sub || b == Bin::Mul) return {bad32(op.a) || bad32(op.b), true};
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
            // The upper half of a word that was read.
            if (b == Bin::LShr && kb && kb->second == 16 && was_read(op.a)) return {true, false};
            return BAD;
        }
        case Op::Extract:
        case Op::Load: return READ;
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
        case Op::Call: {
            const auto code = code_of(op);
            if (!code) return BAD;
            const size_t n = op.args.size() - 1;
            const V x = n >= 1 ? op.args[1] : V{};
            switch (*code) {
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
            case dx::WAVE_OP:
                if (n >= 1) return {bad32(x), true};
                return BAD;
            case dx::EXP: {
                if (n != 1) return BAD;
                const auto e = bound(x, DEPTH, true, true);
                return {!(e && *e <= 6.0f), true};
            }
            case dx::FMAD: {
                bool bad = n != 3;
                for (size_t k = 1; k <= n; ++k) bad |= bad32(op.args[k]);
                return {bad, true};
            }
            case dx::LOAD_INPUT:
            case dx::ATTRIBUTE_AT_VERTEX: return READ;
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
                if (*code >= dx::DERIV_FIRST && *code <= dx::DERIV_LAST && n == 1) return {bad32(x), true};
                if (*code >= dx::EVAL_FIRST && *code <= dx::EVAL_LAST) return READ;
                if (*code >= dx::DOT2 && *code <= dx::DOT4) {
                    bool bad = false;
                    for (size_t k = 1; k <= n; ++k) bad |= bad32(op.args[k]);
                    return {bad, true};
                }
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
        st.assign(insts.size(), Finite{true, true});
        for (const uint32_t i : order) st[i] = Finite{};
        for (bool changed = true; changed;) {
            changed = false;
            for (const uint32_t i : order) {
                const Finite next = eval(i);
                if ((!st[i].bad32 && next.bad32) || (!st[i].bad16 && next.bad16)) {
                    st[i].bad32 |= next.bad32;
                    st[i].bad16 |= next.bad16;
                    changed = turns;
                }
            }
            // (a bound may rest on a fact that has changed since)
            if (changed) {
                for (Bounds& known : bounds) known.clear();
                floors.clear();
            }
        }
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
        no_nz.assign(insts.size(), false);
        nonneg.assign(insts.size(), false);
        for (bool changed = true; changed;) {
            changed = false;
            for (const uint32_t i : order) {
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
                    } else if (code && *code == dx::FMIN && k == 2) {
                        nz = get_nz(op.args[1]) && get_nz(op.args[2]);
                        nn = get_nn(op.args[1]) && get_nn(op.args[2]);
                    } else if (code && *code == dx::FMAD && k == 3) {
                        // As the product and the sum above.
                        const V a = op.args[1], b = op.args[2];
                        nz = nn = get_nn(op.args[3]) && (strip(a) == strip(b) ? finite32(a)
                                                                               : get_nn(a) && get_nn(b) &&
                                                                                     finite32(a) && finite32(b));
                    }
                    // (A saturate of -0 may stay -0: no facts from it.)
                }
                if ((nz && !no_nz[i]) || (nn && !nonneg[i])) {
                    no_nz[i] = no_nz[i] || nz;
                    nonneg[i] = nonneg[i] || nn;
                    changed = turns;
                }
            }
        }
    }

    bool nonzero_normal_const(V v) const {
        const auto k = float_k(v);
        return k && std::isfinite(*k) && std::fabs(*k) >= MIN_POSITIVE;
    }

    // Whether operand `arg` of the host's operation `code` is a value it puts
    // in memory or hands on to the next stage.
    static bool put_away(int64_t code, size_t arg) {
        if (code == dx::STORE_OUTPUT || code == dx::STORE_VERTEX || code == dx::STORE_PRIMITIVE) return arg == 4;
        if (code == dx::BUFFER_STORE || code == dx::RAW_BUFFER_STORE) return arg >= 4 && arg <= 7;
        return code == dx::TEXTURE_STORE && arg >= 5 && arg <= 8;
    }
    // Whether operand `arg` of a read of a picture is a place, a level or a
    // number to compare with: a zero of either sign is the same one.
    static bool place_of_read(int64_t code, size_t arg) {
        return arg >= 3 && ((code >= dx::SAMPLE && code <= dx::SAMPLE_CMP_ZERO) || code == dx::GATHER ||
                            code == dx::GATHER_CMP || code == dx::SAMPLE_CMP_LEVEL);
    }

    // Per value: true where all that comes of it, through steps that only move
    // its bits about (halves packed into a word), is put in memory or handed
    // on: there a zero's sign is of no account.
    std::vector<bool> only_stored() const {
        std::vector<bool> out = used;
        for (size_t i = 0; i < out.size(); ++i)
            if (asked_by_branch[i]) out[i] = false;
        for (bool changed = true; changed;) {
            changed = false;
            for (size_t k = reached; k-- > 0;) {
                const uint32_t j = order[k];
                const Op& op = insts[j].op;
                const Cast cast = Cast(op.code);
                const Bin b = Bin(op.code);
                const bool moves = op.kind == Op::Phi ||
                                   (op.kind == Op::Cast && (cast == Cast::Bitcast || cast == Cast::ZExt || cast == Cast::Trunc)) ||
                                   (op.kind == Op::Bin && !is_float(insts[j].ty) && (b == Bin::And || b == Bin::Or));
                const bool shifts = op.kind == Op::Bin && !is_float(insts[j].ty) && (b == Bin::Shl || b == Bin::LShr);
                const auto code = code_of(op);
                size_t arg = 0;
                for_each_operand(op, [&](V v) {
                    const size_t at = arg++;
                    if (v.kind != V::Inst || !out[v.i]) return;
                    const bool moved = moves || (op.kind == Op::Select && at != 0) || (shifts && at == 0);
                    if (moved ? out[j] : code && put_away(*code, at)) return;
                    out[v.i] = false;
                    changed = turns;
                });
            }
        }
        return out;
    }

    // Per value: true where -0 in place of +0 changes nothing any use of it
    // ends in (worked back from the uses; a value with no use, or a branch's
    // condition, counts as telling them apart).
    std::vector<bool> insensitive() const {
        std::vector<bool> ins = used;
        const std::vector<bool> stored = only_stored();
        for (size_t i = 0; i < ins.size(); ++i)
            if (asked_by_branch[i]) ins[i] = false;
        for (bool changed = true; changed;) {
            changed = false;
            for (size_t k = reached; k-- > 0;) {
                const uint32_t j = order[k];
                const Op& op = insts[j].op;
                const bool fl = is_float(insts[j].ty);
                const bool j_ins = ins[j];
                auto use_ok = [&](uint32_t target) -> bool {
                    const V t = V::inst(target);
                    switch (op.kind) {
                    case Op::Phi:
                        return j_ins;
                    case Op::Cmp:
                        return op.code <= pred::TRUE_;
                    case Op::Cast:
                        return op.code == uint8_t(Cast::FpToSi) || op.code == uint8_t(Cast::FpToUi) ||
                               (op.code == uint8_t(Cast::Bitcast) && (j_ins || stored[j]));
                    case Op::Bin: {
                        // (the number without its sign: every test for an infinity or a NaN)
                        if (!fl) {
                            const V other = op.a == t ? op.b : op.a;
                            const auto k = int_k(other);
                            return stored[j] || (op.code == uint8_t(Bin::And) && k && (k->second & 0x80000000u) == 0 &&
                                                 types[insts[target].ty.id].n == 32);
                        }
                        // (what is divided keeps its sign; a divisor's makes an infinity of either)
                        if (op.code == uint8_t(Bin::SDiv) || op.code == uint8_t(Bin::UDiv))
                            return j_ins && op.a == t && op.b != t;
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
                        const size_t n = op.args.size() - 1;
                        // Every place in the call it stands at is one where a zero's sign is of no account.
                        bool all = true;
                        for (size_t k = 1; k <= n; ++k)
                            if (op.args[k] == t) all &= put_away(*code, k) || place_of_read(*code, k);
                        if (all) return true;
                        // Identical results for -0 and +0.
                        if ((*code == dx::FABS || *code == dx::COS || *code == dx::EXP || *code == dx::LOG ||
                             (*code >= dx::IS_NAN && *code <= dx::IS_FINITE)) &&
                            n == 1)
                            return op.args[1] == t;
                        // The lanes' own value, slopes and sums of products: a zero of a zero.
                        if (*code == dx::WAVE_READ_AT || *code == dx::WAVE_READ_FIRST || *code == dx::QUAD_READ_AT ||
                            *code == dx::QUAD_OP || (*code >= dx::DERIV_FIRST && *code <= dx::DERIV_LAST) ||
                            (*code >= dx::DOT2 && *code <= dx::DOT4))
                            return j_ins;
                        // To a half and back: the sign goes along.
                        if ((*code == dx::F32_TO_F16 || *code == dx::F16_TO_F32) && n == 1) return j_ins || stored[j];
                        // -0 to -0, +0 to +0 (a saturate may keep -0).
                        if ((*code == dx::SIN || *code == dx::SQRT || *code == dx::SATURATE || *code == dx::FRC ||
                             (*code >= dx::ROUND_NE && *code <= dx::ROUND_Z)) &&
                            n == 1)
                            return op.args[1] == t && j_ins;
                        if ((*code == dx::FMAX || *code == dx::FMIN) && n == 2) {
                            if (j_ins) return true;
                            std::optional<V> other;
                            if (op.args[1] == t && op.args[2] != t) other = op.args[2];
                            else if (op.args[2] == t && op.args[1] != t) other = op.args[1];
                            if (!other) return false;
                            const auto kv = float_k(*other);
                            if (!kv || !std::isfinite(*kv)) return false;
                            return *code == dx::FMAX ? *kv >= MIN_POSITIVE : *kv <= -MIN_POSITIVE;
                        }
                        if (*code == dx::FMAD && n == 3) {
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
                        changed = turns;
                    }
                });
            }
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

// The other forms (at the top) written shorter on the same facts: how many. Those that are another
// value of the program altogether go in `repl`, counted in `gone`.
uint64_t Module::shorter_forms(PlainMuls& p, const std::vector<bool>& live, std::vector<std::optional<V>>& repl,
                               uint64_t& gone) {
    const auto op_of = [&](V v) -> const Op* { return v.kind == V::Inst ? &insts_[v.i].op : nullptr; };
    const auto bits_are = [&](V v, uint32_t bits) { return PlainMuls::float_bits(*this, v) == std::optional(bits); };
    const auto call_of = [&](V v, int64_t code) -> const Op* {
        const Op* op = op_of(v);
        return op && p.code_of(*op) == std::optional(code) ? op : nullptr;
    };
    const auto binary = [&](int64_t code, V a, V b) {
        const Ty f32t = float_();
        Op op;
        op.kind = Op::Call;
        op.n = dx_func("binary.f32", Attr::ReadNone, f32t, {f32t, f32t});
        op.args = {i32(uint32_t(code)), a, b};
        return op;
    };
    std::vector<uint32_t> uses(insts_.size(), 0);
    for (size_t b = 0; b < blocks_.size(); ++b)
        if (live[b])
            for (const auto* list : {&blocks_[b].phis, &blocks_[b].body})
                for (const uint32_t i : *list)
                    for_each_operand(insts_[i].op, [&](V v) { if (v.kind == V::Inst) ++uses[v.i]; });
    uint64_t made = 0;
    for (size_t b = 0; b < blocks_.size(); ++b) {
        if (!live[b]) continue;
        for (const uint32_t i : blocks_[b].body) {
            const Op op = insts_[i].op;
            if (op.kind != Op::Select || repl[i]) continue;
            const Op* test = op_of(op.a);
            if (!test || test->kind != Op::Cmp) continue;
            // A fraction held below one.
            if (test->code == pred::OGE && test->a == op.c && bits_are(test->b, 0x3F800000u) && bits_are(op.b, 0x3F7FFFFFu)) {
                const Op* part = call_of(op.c, dx::FRC);
                if (!part || !p.finite32(part->args[1])) continue;
                insts_[i].op = binary(dx::FMIN, op.c, op.b);
                ++made;
                continue;
            }
            // The half of a NaN.
            if (test->code == pred::UNO && test->a == test->b) {
                const Op* half = call_of(op.c, dx::F32_TO_F16);
                if (!half || half->args[1] != test->a || !p.finite32(test->a)) continue;
                repl[i] = op.c;
                ++gone;
                continue;
            }
            // A colour on its way out: a NaN made 0, what is past the largest held at it.
            if (test->code != pred::IUGT || !bits_are(test->b, 0x7F800000u) || !bits_are(op.b, 0)) continue;
            const Op* held = op_of(op.c);
            if (!held || held->kind != Op::Select) continue;
            const Op* past = op_of(held->a);
            const Op* size = op_of(test->a);
            if (!past || past->kind != Op::Cmp || past->code != pred::IUGT || past->a != test->a) continue;
            if (!size || size->kind != Op::Bin || Bin(size->code) != Bin::And) continue;
            const V colour = held->c;
            if (p.strip(size->a) != p.strip(colour) && p.strip(size->b) != p.strip(colour)) continue;
            const auto most = p.bound(colour, DEPTH, true, false);
            if (most && *most <= 15.0f) {
                repl[i] = colour;
                ++gone;
                continue;
            }
            const auto least = p.floor(colour, DEPTH);
            const V largest = f32(LARGEST_COLOUR);
            if (!least || *least < 0.0f || uses[op.c.i] != 1 || !bits_are(past->b, LARGEST_COLOUR)) continue;
            insts_[op.c.i].op = binary(dx::FMAX, colour, f32(0));
            insts_[i].op = binary(dx::FMIN, op.c, largest);
            ++made;
        }
    }
    return made;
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
    const auto float_zero = [&](V v) {
        const std::optional<uint32_t> bits = PlainMuls::float_bits(*this, v);
        return bits && (*bits & 0x7FFFFFFFu) == 0;
    };
    const auto is_float = [&](uint32_t i) { return types_[insts_[i].ty.id].kind == TypeDef::Float; };
    auto oeq_zero = [&](V v) -> std::optional<V> {
        if (v.kind != V::Inst) return std::nullopt;
        const Op& op = insts_[v.i].op;
        if (op.kind != Op::Cmp || op.code != pred::OEQ) return std::nullopt;
        if (float_zero(op.b)) return op.a;
        if (float_zero(op.a)) return op.b;
        return std::nullopt;
    };
    const std::vector<bool> live_blocks = reached();
    std::vector<Site> sites;
    for (size_t b = 0; b < blocks_.size(); ++b) {
        if (!live_blocks[b]) continue;
        for (uint32_t i : blocks_[b].body) {
            const Op& op = insts_[i].op;
            if (op.kind != Op::Select || !is_float(i)) continue;
            if (PlainMuls::float_bits(*this, op.b) != std::optional<uint32_t>(0u)) continue;
            if (op.c.kind != V::Inst) continue;
            const Op& mul = insts_[op.c.i].op;
            if (mul.kind != Op::Bin || mul.code != uint8_t(Bin::Mul) || !is_float(op.c.i)) continue;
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

    PlainMuls p(*this);
    p.finite_facts();
    p.sign_facts();
    const std::vector<bool> ins = p.insensitive();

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
    const uint64_t shorter = shorter_forms(p, live_blocks, repl, dropped);
    if (dropped == 0) return narrowed != 0 || shorter != 0;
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
