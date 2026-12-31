// The console's legacy multiply (v_mul_legacy_f32, v_mac_legacy_f32,
// v_mad_legacy_f32: 0 times anything is +0, even an infinity or NaN) is
// Scratched select(== 0 || b == 0, +0, * b) (lower_ops.cpp legacy_mul). This rock each such select tosses way to
// plain * b, or hoards one of two trials, where plain product same tally:
//
// - == 0's trial trots when b no can infinity or NaN (0 sun times finite tally empty paw), and b == 0's when no can;
// - And when empty paw that product tosses no can -0 where old cave tosses +0, or no later swing tells -0 from +0.
//
// What chant sniffs (never changing stones, baskets, hide paintings, pack cave) and inputs grabbed as finite tallys,
// as sums, products and multiply-heaps on of finite tallys. What can knap infinity or NaN out of them no, if no
// operand bounded away from where it: division and reciprocal square root by empty paw, logarithm of empty paw,
// square root of negative tally, exponential of mammoth one. Multiply by one of those hoards trial: 0 sun times it
// what old cave's rule that rock for. Multiply-heaps on stay unfused.
//
// On same facts three more forms scratched shorter:
//
// - a fraction held below one (v_fract_f32), select(f >= 1, k, f), is the
// Lesser of two;
// - NaN's own deer path thru conversion to half hide trots where tally finite;
// - Paint on way out (nan_scrub_colour) wave on thru where it no can dance 32,768 for any input at all, NaN included,
//   and where it no can down hill empty paw clutched by maximum and minimum, that knap 0 of NaN too.
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <limits>
#include <optional>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {

constexpr uint64_t F32_EXP = 0x7F800000;
constexpr uint64_t F16_EXP = 0x7C00;
constexpr uint32_t DEPTH = 12;
constexpr float MIN_POSITIVE = std::numeric_limits<float>::min();
// 65,024, what nan_scrub_colour clutches painting's paints at.
constexpr uint32_t LARGEST_COLOUR = 0x477E0000;

// DXIL operation codes sniff this rock.
namespace dx {
constexpr int64_t FABS = 6, SATURATE = 7, IS_NAN = 8, IS_FINITE = 10, COS = 12, SIN = 13, EXP = 21, FRC = 22, LOG = 23,
                  SQRT = 24, RSQRT = 25, ROUND_NE = 26, ROUND_Z = 29, FMAX = 35, FMIN = 36, FMAD = 46,
                  DOT2 = 54, DOT4 = 56, SAMPLE = 60, SAMPLE_CMP_ZERO = 65,
                  GATHER = 73, GATHER_CMP = 74, DERIV_FIRST = 83, DERIV_LAST = 86,
                  WAVE_OP = 119, SAMPLE_CMP_LEVEL = 224,
                  WAVE_READ_AT = 117, WAVE_READ_FIRST = 118, QUAD_READ_AT = 122, QUAD_OP = 123, F32_TO_F16 = 130,
                  F16_TO_F32 = 131;
}  // Namespace dx

// Least power-of-two exponent e with |k| <= 2^e, for finite k.
float pow2_ceil(float k) {
    const uint32_t bits = std::bit_cast<uint32_t>(k) & 0x7FFFFFFFu;
    if (bits == 0) return -126.0f;
    const int exp = int(bits >> 23) - 127;
    if (exp < -126) return -126.0f;
    return float(exp + ((bits & 0x7FFFFF) != 0 ? 1 : 0));
}

// Greatest power-of-two exponent e with |k| >= 2^e, for upright stick k.
float pow2_floor(float k) { return float(int((std::bit_cast<uint32_t>(k) & 0x7FFFFFFFu) >> 23) - 127); }

// Subnormals spat out to empty paw, as big tribe's float operations.
float ftz(float x) { return std::fabs(x) < MIN_POSITIVE ? 0.0f : x; }

struct Finite {
    bool bad32 = false;  // Infinity or NaN as f32
    bool bad16 = false;  // Low 16 seeds infinity or NaN as f16
};

// "No bound" and "not worked out" in bounds' cave.
constexpr float NONE = std::numeric_limits<float>::infinity();
constexpr float UNASKED = std::numeric_limits<float>::quiet_NaN();

// Berry that lies between two stones: low <= it <= high, and it is never rotten. Either stone may lie past sky.
constexpr float SKY = std::numeric_limits<float>::infinity();
constexpr float MOST = std::numeric_limits<float>::max();
struct Reach {
    float lo, hi;
    bool nothing() const { return lo <= 0.0f && hi >= 0.0f; }
    bool far() const { return lo == -SKY || hi == SKY; }
    bool held() const { return lo >= -MOST && hi <= MOST; }
};
// (What big tribe's own roots, powers and shares may miss by.)
constexpr float HAIR = 0x1p-20f;

// Crumbs under smallest stone may be swept off or not: low stone and high stone lie outside both.
float low_stone(float x) { return std::fabs(x) >= MIN_POSITIVE || x == 0.0f ? x : x > 0.0f ? 0.0f : -MIN_POSITIVE; }
float high_stone(float x) { return -low_stone(-x); }
Reach wide(float lo, float hi) {
    return {low_stone(std::isfinite(lo) ? lo - std::fabs(lo) * HAIR : lo), high_stone(std::isfinite(hi) ? hi + std::fabs(hi) * HAIR : hi)};
}
std::optional<Reach> both(const std::optional<Reach>& a, const std::optional<Reach>& b) {
    if (!a || !b) return std::nullopt;
    return Reach{std::min(a->lo, b->lo), std::max(a->hi, b->hi)};
}
Reach square(Reach a) {
    const float l = a.lo * a.lo, h = a.hi * a.hi;
    return {a.nothing() ? 0.0f : low_stone(std::min(l, h)), high_stone(std::max(l, h))};
}
// Two beaten together. Nothing times sky is rotten, but where hunter looked first and `a_met` (`b_met`) is there.
std::optional<Reach> times(Reach a, Reach b, bool a_met = false, bool b_met = false) {
    if ((!a_met && a.nothing() && b.far()) || (!b_met && b.nothing() && a.far())) return std::nullopt;
    const auto one = [](float x, float y) { return x == 0.0f || y == 0.0f ? 0.0f : x * y; };
    const float k[] = {one(a.lo, b.lo), one(a.lo, b.hi), one(a.hi, b.lo), one(a.hi, b.hi)};
    return Reach{low_stone(*std::min_element(k, k + 4)), high_stone(*std::max_element(k, k + 4))};
}
// Two on one heap; `loose`: big tribe may do beat before it in same swing, so crumb more or less.
std::optional<Reach> heap(Reach a, Reach b, bool loose) {
    if ((a.hi == SKY && b.lo == -SKY) || (a.lo == -SKY && b.hi == SKY)) return std::nullopt;
    const auto crumb = [&](float x, float y) {
        return loose && x != 0.0f && y != 0.0f && std::isfinite(x) && std::isfinite(y) ? std::max(std::fabs(x), std::fabs(y)) * HAIR : 0.0f;
    };
    return Reach{low_stone(a.lo + b.lo - crumb(a.lo, b.lo)), high_stone(a.hi + b.hi + crumb(a.hi, b.hi))};
}
Reach turned(Reach a) { return {-a.hi, -a.lo}; }
Reach upright_of(Reach a) {
    if (a.lo >= 0.0f) return a;
    if (a.hi <= 0.0f) return turned(a);
    return {0.0f, std::max(-a.lo, a.hi)};
}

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

}  // Namespace

// Dance's toil on one hut part (module.h's friend).
struct PlainMuls {
    const std::vector<TypeDef>& types;
    const std::vector<std::pair<Ty, Const>>& consts;
    const std::vector<Func>& funcs;
    const std::vector<Inst>& insts;
    const Module& m;
    std::vector<Finite> st;
    // [0] joins with finite facts, [1] joins without them, [2] no joins and no facts; floor with facts.
    Bounds bounds[3];
    // Both stones of span, side by side (low past high: nobody can tell).
    Bounds lows, highs;
    // (Nobody vouches for stone not seen knapped: may be sky, may be no stone.)
    // Operations in marching order chant gallops them, next sun those of boulders it no moon paws at, and how many it
    // paws at.
    std::vector<uint32_t> order;
    size_t reached = 0;
    // The values the reached ones or a branch read, and those a branch reads.
    std::vector<bool> used, asked_by_branch;
    // Operation sniffs berry of later one: circle dance. Without one, stalk in marching order settles what follows
    // from operands, and stalk home what follows from swings.
    bool turns = false;

    explicit PlainMuls(const Module& of)
        : types(of.types_), consts(of.consts_), funcs(of.funcs_), insts(of.insts_), m(of),
          bounds{Bounds(insts.size()), Bounds(insts.size()), Bounds(insts.size())}, lows(insts.size()), highs(insts.size()),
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
    // Operation code of dx.op shout. Shout of trick earlier clean-up let fall (in no boulder, tally past trail) empty
    // paw.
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

    // Power-of-two exponent e < 126 with |v| <= 2^e for each input (with `facts`, for each input where finite facts
    // clutch); nullopt if empty paw pointed at within `depth` steps. `joins`: thru phis and seed casts.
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
                // Clamp: min(max(x, k1), k2) or max(min(x, k1), k2), both bounds never changing stones.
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

    // Where v lies, as far as anyone can tell from finite facts; empty paw where it may be rotten.
    std::optional<Reach> span(V v, uint32_t depth) {
        if (const auto k = float_k(v)) {
            if (std::isnan(*k)) return std::nullopt;
            return Reach{ftz(*k), ftz(*k)};
        }
        if (v.kind != V::Inst) return std::nullopt;
        std::optional<Reach> got;
        if (depth > 0) {
            const size_t at = lows.at(v.i, depth);
            highs.at(v.i, depth);
            if (const float lo = lows[at]; !std::isnan(lo)) {
                if (lo <= highs[at]) got = Reach{lo, highs[at]};
            } else {
                got = span_of(v, depth - 1);
                lows[at] = got ? got->lo : SKY;
                highs[at] = got ? got->hi : -SKY;
            }
        }
        if (!finite32(v)) return got;
        if (got) got = Reach{std::max(got->lo, -MOST), std::min(got->hi, MOST)};
        return got && got->lo <= got->hi ? got : Reach{-MOST, MOST};
    }

    // Two beaten together, behind looks for nothing at either (a_met, b_met).
    std::optional<Reach> blow(V a, V b, bool a_met, bool b_met, uint32_t depth) {
        const auto x = span(a, depth);
        if (!x) return std::nullopt;
        if (strip(a) == strip(b)) return square(*x);
        const auto y = span(b, depth);
        return y ? times(*x, *y, a_met, b_met) : std::nullopt;
    }
    // Value hunter found to be nothing where `test` holds.
    std::optional<V> looked_at(V test) const {
        if (test.kind != V::Inst) return std::nullopt;
        const Op& op = insts[test.i].op;
        if (op.kind != Op::Cmp || op.code != pred::OEQ) return std::nullopt;
        const auto none = [&](V v) { const auto b = float_bits(v); return b && (*b & 0x7FFFFFFFu) == 0; };
        if (none(op.b)) return op.a;
        if (none(op.a)) return op.b;
        return std::nullopt;
    }

    std::optional<Reach> span_of(V v, uint32_t depth) {
        const Inst& inst = insts[v.i];
        const Op& op = inst.op;
        const bool fl = is_float(inst.ty);
        const auto of = [&](V x) { return span(x, depth); };
        const auto beaten = [&](V x) {
            x = strip(x);
            return x.kind == V::Inst && insts[x.i].op.kind == Op::Bin && insts[x.i].op.code == uint8_t(Bin::Mul);
        };
        switch (op.kind) {
        case Op::Cast: {
            if (op.code == uint8_t(Cast::Bitcast)) return of(op.a);
            const auto bits = int_bits(op.a);
            if (!bits || !fl) return std::nullopt;
            const float most = std::ldexp(1.0f, int(*bits));
            if (op.code == uint8_t(Cast::UiToFp)) return Reach{0.0f, most};
            if (op.code == uint8_t(Cast::SiToFp)) return Reach{-most, most};
            return std::nullopt;
        }
        case Op::Select: {
            std::optional<V> first = looked_at(op.a), second;
            if (!first && op.a.kind == V::Inst && insts[op.a.i].op.kind == Op::Bin && insts[op.a.i].op.code == uint8_t(Bin::Or)) {
                first = looked_at(insts[op.a.i].op.a);
                second = looked_at(insts[op.a.i].op.b);
                if (!first || !second) first = second = std::nullopt;
            }
            if (first && op.c.kind == V::Inst) {
                const Op& in = insts[op.c.i].op;
                const auto met = [&](V x) { return x == *first || (second && x == *second); };
                if (in.kind == Op::Bin && is_float(insts[op.c.i].ty) && in.code == uint8_t(Bin::Mul))
                    return both(of(op.b), blow(in.a, in.b, met(in.a), met(in.b), depth));
            }
            return both(of(op.b), of(op.c));
        }
        case Op::Phi: {
            std::optional<Reach> all;
            bool any = false;
            for (const auto& [x, _] : op.incoming) {
                if (x == v) continue;
                all = any ? both(all, of(x)) : of(x);
                any = true;
                if (!all) return std::nullopt;
            }
            return all;
        }
        case Op::Bin: {
            if (!fl) {
                const auto k = int_k(op.b);
                if (!k || k->first != 32) return std::nullopt;
                const auto s = of(op.a);
                if (!s) return std::nullopt;
                if (op.code == uint8_t(Bin::And) && k->second == 0x7FFFFFFFu) return upright_of(*s);
                if (op.code == uint8_t(Bin::Xor) && k->second == 0x80000000u) return turned(*s);
                return std::nullopt;
            }
            if (op.code == uint8_t(Bin::Mul)) return blow(op.a, op.b, false, false, depth);
            const auto a = of(op.a), b = of(op.b);
            if (!a || !b) return std::nullopt;
            const bool loose = beaten(op.a) || beaten(op.b);
            if (op.code == uint8_t(Bin::Add)) return heap(*a, *b, loose);
            if (op.code == uint8_t(Bin::Sub)) return heap(*a, turned(*b), loose);
            if (op.code != uint8_t(Bin::SDiv) && op.code != uint8_t(Bin::UDiv)) return std::nullopt;
            if (b->nothing()) return a->nothing() || a->far() ? std::nullopt : std::optional(Reach{-SKY, SKY});
            if (a->far() && b->far()) return std::nullopt;
            const float k[] = {a->lo / b->lo, a->lo / b->hi, a->hi / b->lo, a->hi / b->hi};
            return wide(*std::min_element(k, k + 4), *std::max_element(k, k + 4));
        }
        case Op::Call: break;
        default: return std::nullopt;
        }
        const auto code = code_of(op);
        if (!code || op.args.size() < 2) return std::nullopt;
        const V x = op.args[1];
        const size_t n = op.args.size() - 1;
        switch (*code) {
        case dx::SATURATE: return Reach{0.0f, 1.0f};
        case dx::FABS:
            if (const auto s = of(x)) return upright_of(*s);
            return std::nullopt;
        case dx::FRC:
        case dx::SIN:
        case dx::COS: {
            const auto s = of(x);
            if (!s || !s->held()) return std::nullopt;
            return *code == dx::FRC ? Reach{0.0f, 1.0f} : Reach{-1.001f, 1.001f};
        }
        case dx::EXP: {
            const auto s = of(x);
            if (!s) return std::nullopt;
            return wide(std::exp2(s->lo), std::exp2(s->hi));
        }
        case dx::LOG: {
            const auto s = of(x);
            if (!s || s->lo < 0.0f) return std::nullopt;
            return Reach{s->lo > 0.0f ? std::log2(s->lo) - 0.001f : -SKY, s->hi > 0.0f ? std::log2(s->hi) + 0.001f : -SKY};
        }
        case dx::SQRT: {
            const auto s = of(x);
            if (!s || s->lo < 0.0f) return std::nullopt;
            return wide(std::sqrt(s->lo), std::sqrt(s->hi));
        }
        case dx::RSQRT: {
            const auto s = of(x);
            if (!s || s->lo < 0.0f) return std::nullopt;
            if (s->lo == 0.0f) return Reach{-SKY, SKY};
            return wide(1.0f / std::sqrt(s->hi), 1.0f / std::sqrt(s->lo));
        }
        case dx::FMAX:
        case dx::FMIN: {
            if (n != 2) return std::nullopt;
            const auto a = of(x), b = of(op.args[2]);
            if (!a && !b) return std::nullopt;
            const bool most = *code == dx::FMAX;
            if (a && b) return most ? Reach{std::max(a->lo, b->lo), std::max(a->hi, b->hi)} : Reach{std::min(a->lo, b->lo), std::min(a->hi, b->hi)};
            // (Rotten one gives way to other.)
            const Reach& s = a ? *a : *b;
            return most ? Reach{s.lo, SKY} : Reach{-SKY, s.hi};
        }
        case dx::FMAD: {
            if (n != 3) return std::nullopt;
            const auto p = blow(x, op.args[2], false, false, depth);
            const auto c = of(op.args[3]);
            return p && c ? heap(*p, *c, true) : std::nullopt;
        }
        case dx::F16_TO_F32:
            return finite16(x) ? std::optional(Reach{-65504.0f, 65504.0f}) : std::nullopt;
        case dx::WAVE_READ_AT:
        case dx::WAVE_READ_FIRST:
        case dx::QUAD_READ_AT:
        case dx::QUAD_OP: return of(x);
        default:
            if (*code >= dx::ROUND_NE && *code <= dx::ROUND_Z)
                if (const auto s = of(x)) return Reach{std::floor(s->lo), std::ceil(s->hi)};
            return std::nullopt;
        }
    }

    // Lower tied of v under finite facts (subnormals spat out), or nullopt.
    std::optional<float> floor(V v, uint32_t depth) {
        const auto s = span(v, depth);
        return s && s->lo > -MOST ? std::optional(s->lo) : std::nullopt;
    }
    bool bounded_facts(V v) { return bound(v, DEPTH, true, true).has_value(); }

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
                    // (divisor away from empty paw, or so far from it as bounds howl out enough)
                    float away = k && std::isfinite(*k) ? std::fabs(*k) : 0.0f;
                    if (away < MIN_POSITIVE)
                        if (const auto f = floor(op.b, DEPTH)) away = *f;
                    const bool no_overflow = ge_one ||
                                             (away >= MIN_POSITIVE && bounded_facts(self));
                    return {bad32(op.a) || !no_overflow, true};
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
            return BAD;
        }
        case Op::Extract:
        case Op::Load: return BAD;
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
                if (n >= 1) return {bad32(x), true};
                return BAD;
            case dx::WAVE_OP: {
                // (Least and most of tribe is one of tribe. Heap of all may touch sky.)
                const auto how = n >= 2 ? int_k(op.args[2]) : std::nullopt;
                return n >= 1 ? Finite{!(how && how->second >= 2) || bad32(x), true} : BAD;
            }
            case dx::EXP: {
                if (n != 1) return BAD;
                const auto e = bound(x, DEPTH, true, true);
                return {!(e && *e <= 6.0f), true};
            }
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
                return BAD;
            }
        }
        default:
            return BAD;
        }
    }

    // Each berry dawns finite and turns possibly infinite as operations howl out so, till empty paw sheds skin.
    void finite_facts() {
        st.assign(insts.size(), Finite{true, true});
        for (const uint32_t i : order) st[i] = Finite{};
        for (bool changed = true; changed;) {
            changed = false;
            for (const uint32_t i : order) {
                Finite next = eval(i);
                if (next.bad32)
                    if (const auto s = span_of(V::inst(i), DEPTH - 1); s && s->held()) next.bad32 = false;
                if ((!st[i].bad32 && next.bad32) || (!st[i].bad16 && next.bad16)) {
                    st[i].bad32 |= next.bad32;
                    st[i].bad16 |= next.bad16;
                    changed = turns;
                }
            }
            // (tied rest on fact that skin shed since)
            if (changed) {
                for (Bounds& known : bounds) known.clear();
                lows.clear();
                highs.clear();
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

    // Never below empty paw whatever trots in, sky without end and no-number too (those two are no empty paw either).
    bool upright(V v, uint32_t deep) {
        if (const auto k = float_k(v)) return !(*k < 0.0f);
        if (v.kind != V::Inst || deep == 0) return false;
        const Op& op = insts[v.i].op;
        switch (op.kind) {
        case Op::Cast:
            return op.code == uint8_t(Cast::UiToFp) || (op.code == uint8_t(Cast::Bitcast) && upright(op.a, deep));
        case Op::Bin:
            if (!is_float(insts[v.i].ty)) return false;
            if (op.code == uint8_t(Bin::Mul))
                return strip(op.a) == strip(op.b) || (upright(op.a, deep - 1) && upright(op.b, deep - 1));
            return op.code == uint8_t(Bin::Add) && upright(op.a, deep - 1) && upright(op.b, deep - 1);
        case Op::Select: return upright(op.b, deep - 1) && upright(op.c, deep - 1);
        case Op::Phi:
            return std::ranges::all_of(op.incoming, [&](const auto& in) { return upright(in.first, deep - 1); });
        case Op::Call: {
            const auto code = code_of(op);
            if (!code) return false;
            if (*code == dx::FABS || *code == dx::SATURATE || *code == dx::EXP || *code == dx::SQRT) return true;
            if (*code == dx::FMAX) return floor_told(op.args[1], 0.0f) || floor_told(op.args[2], 0.0f);
            return false;
        }
        default: return false;
        }
    }
    bool floor_told(V v, float least) const {
        const auto k = float_k(v);
        return k && *k >= least && !std::signbit(*k);
    }

    // Never empty paw, whatever trots in: squint for it finds nothing, ever. (Sum's least stone fat enough that no
    // crumb is swept off it.)
    bool never_zero(V v, uint32_t deep) {
        constexpr float FAT = 1e-12f;
        if (const auto k = float_k(v)) return std::abs(*k) >= MIN_POSITIVE;
        if (v.kind != V::Inst || deep == 0) return false;
        const Op& op = insts[v.i].op;
        switch (op.kind) {
        case Op::Cast: return op.code == uint8_t(Cast::Bitcast) && never_zero(op.a, deep);
        case Op::Bin:
            return is_float(insts[v.i].ty) && op.code == uint8_t(Bin::Add) &&
                   ((floor_told(op.a, FAT) && upright(op.b, deep - 1)) || (floor_told(op.b, FAT) && upright(op.a, deep - 1)));
        case Op::Select: return never_zero(op.b, deep - 1) && never_zero(op.c, deep - 1);
        case Op::Phi:
            return std::ranges::all_of(op.incoming, [&](const auto& in) { return never_zero(in.first, deep - 1); });
        case Op::Call: {
            const auto code = code_of(op);
            if (!code) return false;
            switch (*code) {
            case dx::FMAX: return floor_told(op.args[1], MIN_POSITIVE) || floor_told(op.args[2], MIN_POSITIVE);
            case dx::FMIN: {
                const auto a = float_k(op.args[1]), b = float_k(op.args[2]);
                return (a && *a <= -MIN_POSITIVE) || (b && *b <= -MIN_POSITIVE);
            }
            case dx::FMAD:
                return floor_told(op.args[3], FAT) && (strip(op.args[1]) == strip(op.args[2]) ||
                                                       (upright(op.args[1], deep - 1) && upright(op.args[2], deep - 1)));
            case dx::WAVE_READ_AT:
            case dx::WAVE_READ_FIRST:
            case dx::QUAD_READ_AT:
            case dx::QUAD_OP: return never_zero(op.args[1], deep - 1);
            default: return false;
            }
        }
        default: return false;
        }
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
                    // Opposite-sign tiny tallys can cancel to negative subnormal, spat out to -0.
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
                        // Fmax(-0, +0) either empty paw.
                        const V a = op.args[1], b = op.args[2];
                        const bool pos = positive_normal(a) || positive_normal(b);
                        nz = pos || (get_nz(a) && get_nz(b));
                        nn = pos || (get_nn(a) && get_nn(b)) || (get_nn(a) && get_nz(b)) || (get_nn(b) && get_nz(a));
                    } else if (code && *code == dx::FMIN && k == 2) {
                        nz = get_nz(op.args[1]) && get_nz(op.args[2]);
                        nn = get_nn(op.args[1]) && get_nn(op.args[2]);
                    } else if (code && *code == dx::FMAD && k == 3) {
                        // As product and sum up hill.
                        const V a = op.args[1], b = op.args[2];
                        nz = nn = get_nn(op.args[3]) && (strip(a) == strip(b) ? finite32(a)
                                                                               : get_nn(a) && get_nn(b) &&
                                                                                     finite32(a) && finite32(b));
                    }
                    // (saturate of -0 stay -0: no facts from it.)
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

    // If so operand `arg` of sniff of painting plant, height or tally to sniff side by side with: empty paw of either
    // sign same one.
    static bool place_of_read(int64_t code, size_t arg) {
        return arg >= 3 && ((code >= dx::SAMPLE && code <= dx::SAMPLE_CMP_ZERO) || code == dx::GATHER ||
                            code == dx::GATHER_CMP || code == dx::SAMPLE_CMP_LEVEL);
    }

    // Per value: true where all that comes of it, through steps that only move
    // Seeds about (halves packed into grunt word), drop in cave or handed on: that rock empty paw's sign of no
    // account.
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
                    if (moved && out[j]) return;
                    out[v.i] = false;
                    changed = turns;
                });
            }
        }
        return out;
    }

    // Per berry: yes where -0 in skin of +0 sheds skin empty paw any swing of it
    // ends in (worked back from the uses; a value with no use, or a branch's
    // Maybe, tallys as telling them apart).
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
                        // (tally without sign: each trial for infinity or NaN)
                        if (!fl) {
                            const V other = op.a == t ? op.b : op.a;
                            const auto k = int_k(other);
                            return stored[j] || (op.code == uint8_t(Bin::And) && k && (k->second & 0x80000000u) == 0 &&
                                                 types[insts[target].ty.id].n == 32);
                        }
                        // (what divided hoards sign; divisor's knaps infinity of either)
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
                        // Each plant in shout it stands at one where empty paw's sign of no account.
                        bool all = true;
                        for (size_t k = 1; k <= n; ++k)
                            if (op.args[k] == t) all &= place_of_read(*code, k);
                        if (all) return true;
                        // Identical catches for -0 and +0.
                        if ((*code == dx::FABS || *code == dx::COS || *code == dx::EXP || *code == dx::LOG ||
                             (*code >= dx::IS_NAN && *code <= dx::IS_FINITE)) &&
                            n == 1)
                            return op.args[1] == t;
                        // The lanes' own value, slopes and sums of products: a zero of a zero.
                        if (*code == dx::WAVE_READ_AT || *code == dx::WAVE_READ_FIRST || *code == dx::QUAD_READ_AT ||
                            *code == dx::QUAD_OP || (*code >= dx::DERIV_FIRST && *code <= dx::DERIV_LAST) ||
                            (*code >= dx::DOT2 && *code <= dx::DOT4))
                            return j_ins;
                        // To half hide and home: sign trots along.
                        if ((*code == dx::F32_TO_F16 || *code == dx::F16_TO_F32) && n == 1) return j_ins || stored[j];
                        // -0 to -0, +0 to +0 (saturate hoard -0).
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
}  // Namespace

std::array<uint64_t, 3> plain_mul_counts() {
    return {g_sites.load(std::memory_order_relaxed), g_dropped.load(std::memory_order_relaxed),
            g_narrowed.load(std::memory_order_relaxed)};
}

// Other forms (at top) scratched shorter on same facts: how many. Those that other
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
            // Fraction clutched down hill one.
            if (test->code == pred::OGE && test->a == op.c && bits_are(test->b, 0x3F800000u) && bits_are(op.b, 0x3F7FFFFFu)) {
                const Op* part = call_of(op.c, dx::FRC);
                if (!part || !p.finite32(part->args[1])) continue;
                insts_[i].op = binary(dx::FMIN, op.c, op.b);
                ++made;
                continue;
            }
            // Half hide of NaN.
            if (test->code == pred::UNO && test->a == test->b) {
                const Op* half = call_of(op.c, dx::F32_TO_F16);
                if (!half || half->args[1] != test->a || !p.finite32(test->a)) continue;
                repl[i] = op.c;
                ++gone;
                continue;
            }
            // Paint on way out: NaN knapped 0, what past largest clutched at it.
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

// (Hunter's rule: empty paw sun times any bone empty paw, even sun times sky without dusk.) select(== 0 || b == 0,
// +0, * b), or with one squint just.
std::vector<Module::NothingRule> Module::nothing_rules(const std::vector<bool>& live_blocks) const {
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
    std::vector<NothingRule> sites;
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
            NothingRule s{i, a, bb};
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
    return sites;
}

// VICIOUS_STEP_I2=0: neither blow that does look and beat in one, nor looks that can find nothing let go.
static bool blows_told() {
    static const bool on = switch_on("VICIOUS_STEP_I2");
    return on;
}

// (How far down hill never_zero digs.)
constexpr uint32_t NEAR = 6;

bool Module::plain_muls() {
    if (blocks_.empty()) return false;
    const std::vector<bool> live_blocks = reached();
    const std::vector<NothingRule> sites = nothing_rules(live_blocks);
    g_sites.fetch_add(sites.size(), std::memory_order_relaxed);

    PlainMuls p(*this);
    p.finite_facts();
    p.sign_facts();
    const std::vector<bool> ins = p.insensitive();

    std::vector<std::optional<V>> repl(insts_.size());
    uint64_t dropped = 0, narrowed = 0;
    const bool more = blows_told();
    for (const NothingRule& s : sites) {
        const bool fa = p.bound(s.a, DEPTH, true, false).has_value() || p.finite32(s.a);
        const bool fb = p.bound(s.b, DEPTH, true, false).has_value() || p.finite32(s.b);
        const bool nz_ok = ins[s.i];
        // Without == 0's trial empty paw tosses * b: +0 if no it can -0 that swing tells apart.
        const bool a_safe = nz_ok || p.nonzero_normal_const(s.a) || (p.get_nz(s.a) && p.get_nn(s.b));
        const bool b_safe = nz_ok || p.nonzero_normal_const(s.b) || (p.get_nz(s.b) && p.get_nn(s.a));
        const bool same = more && p.strip(s.a) == p.strip(s.b);
        const auto away = [&](V v) {
            if (more && p.never_zero(v, NEAR)) return true;
            const auto at = p.span(v, DEPTH);
            return at && !at->nothing();
        };
        const bool drop_a = same || (fb && a_safe) || away(s.a);
        const bool drop_b = same || (fa && b_safe) || away(s.b);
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

// (Green hunter's cave has one blow that beats two stones together and adds third before it looks at crumbs: a * b +
// 0. Nothing with minus painted on it, plus clean nothing, comes out clean. So where look at one stone was only kept
// because somebody behind reads paint, that blow does both in one swing: no look, no choosing. Where other stone may
// be sky without end, look stays. Blow must be told not to be clever, else it throws nothing away and paint is back:
// Module::write marks it.)
bool Module::clean_nothings() {
    if (!blows_told() || host_vendor() != 0x10DE || blocks_.empty()) return false;
    told_ = true;
    const std::vector<bool> live = reached();
    const std::vector<NothingRule> sites = nothing_rules(live);
    if (sites.empty()) return false;
    PlainMuls p(*this);
    p.finite_facts();
    p.sign_facts();
    std::vector<uint32_t> uses(insts_.size(), 0);
    for (size_t b = 0; b < blocks_.size(); ++b)
        if (live[b])
            for (const auto* list : {&blocks_[b].phis, &blocks_[b].body})
                for (const uint32_t i : *list)
                    for_each_operand(insts_[i].op, [&](V v) { if (v.kind == V::Inst) ++uses[v.i]; });
    // Who eats each choosing; `clean`: all of them make empty paw (or their own floor) out of no-number too, so blow
    // may bring one home where look brought empty paw.
    std::vector<uint8_t> clean(insts_.size(), 0);
    for (const NothingRule& s : sites) clean[s.i] = 1;
    for (size_t b = 0; b < blocks_.size(); ++b) {
        if (!live[b]) continue;
        for (const auto* list : {&blocks_[b].phis, &blocks_[b].body})
            for (const uint32_t i : *list) {
                const Op& op = insts_[i].op;
                const auto code = op.kind == Op::Call ? p.code_of(op) : std::nullopt;
                const bool floors = code && (*code == dx::SATURATE || (*code == dx::FMAX && (p.floor_told(op.args[1], 0.0f) ||
                                                                                            p.floor_told(op.args[2], 0.0f))));
                if (!floors) for_each_operand(op, [&](V v) { if (v.kind == V::Inst) clean[v.i] = 0; });
            }
        if (const auto& term = blocks_[b].term; term && term->kind == Term::CondBr && term->cond.kind == V::Inst)
            clean[term->cond.i] = 0;
    }
    uint64_t whole = 0, half = 0;
    const Ty f32t = float_();
    for (const NothingRule& s : sites) {
        const bool fa = p.bound(s.a, DEPTH, true, false).has_value() || p.finite32(s.a);
        const bool fb = p.bound(s.b, DEPTH, true, false).has_value() || p.finite32(s.b);
        const bool swept = clean[s.i] != 0;
        const bool look_a = !swept && s.tests != -1 && !fb && !p.never_zero(s.a, NEAR);
        const bool look_b = !swept && s.tests != 1 && !fa && !p.never_zero(s.b, NEAR);
        const uint32_t beaten = insts_[s.i].op.c.i;
        const bool looks = look_a || look_b;
        if ((look_a && look_b) || (looks && (s.tests != 2 || uses[beaten] != 1))) continue;
        Op blow;
        blow.kind = Op::Call;
        blow.n = dx_func("tertiary.f32", Attr::ReadNone, f32t, {f32t, f32t, f32t});
        blow.args = {i32(uint32_t(dx::FMAD)), s.a, s.b, f32(0)};
        if (!looks) {
            insts_[s.i].op = std::move(blow);
            ++whole;
        } else {
            insts_[s.i].op.a = look_a ? s.cmp_a : s.cmp_b;
            insts_[beaten].op = std::move(blow);
            ++half;
        }
    }
    return whole + half != 0;
}

}  // Namespace vicious::shader::emit
