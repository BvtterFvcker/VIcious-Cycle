// The console compiler writes operations its instruction set lacks as
// sequences of those it has. Here each such sequence that has one operation on
// the host is made that operation, with the same bits for every input:
//
// - The 32-bit unsigned divide and remainder by a reciprocal: an estimate of
//   2^32 / y from the float reciprocal, one step of refinement, the product's
//   upper half and two corrections. For y != 0 that is the exact quotient and
//   remainder; for y == 0 the sequence has a value too (the quotient x + 1, or
//   2 where x is 0, and the remainder x), kept behind a select unless y is
//   shown not to be 0.
// - A field taken by a shift up and down again, or a mask of the low bits: the
//   24-bit multiplies' operands. One mask, or nothing where the value is shown
//   to fit.
// - A question to the wave whose answer is the asking lane's own value, as every
//   lane that asks holds the same: the value.
// - The lower of a value and a bound (every buffer offset has one, Shader::op;
//   a descriptor's index too), where the value is shown to be within it: the
//   value. Made last, as the joining of reads knows the offsets by their bounds.
// - The address of a read through a view that begins early: two steps a read in
//   place of four, behind the joining of reads too.
//
// The bounds shown rest only on the operations themselves and on the ranges
// Direct3D gives its thread, group and lane numbers; not on values read from
// another lane, which the host does not define for a lane that is not running.
// The medians of three between constants are written as clamps where they are
// lowered (Lower::med3), and the loops that serve one group of lanes with the
// same value per pass are found in the console's code (resource/resource.cpp).
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "shader/emit/env.h"
#include "shader/emit/module.h"
#include "shader/emit/shader.h"

namespace vicious::shader::emit {

namespace {

constexpr int DEEP = 16;
// 2^32 - 512 as a float: the scale of the reciprocal's estimate.
constexpr uint32_t ESTIMATE_SCALE = 0x4F7F'FFFE;
constexpr uint32_t ONE = 0x3F80'0000;

// dx.op codes.
constexpr int64_t UMAX = 39, UMIN = 40, UMUL = 42, UBFE = 52, GROUP_ID = 94, THREAD_ID = 93, THREAD_IN_GROUP = 95,
                  FLAT_IN_GROUP = 96, LANE_INDEX = 111, FIRST_LANE = 118;

// Divides, paw prints trotted, paw prints knapped one, bounds trotted, footpaths shortened, warnings that fingers
// differ taken back; all chants in one pack.
std::atomic<uint64_t> g_forms[7];

}  // namespace

std::array<uint64_t, 7> pc_form_counts() {
    return {g_forms[0].load(), g_forms[1].load(), g_forms[2].load(), g_forms[3].load(),
            g_forms[4].load(), g_forms[5].load(), g_forms[6].load()};
}

bool Module::worked_out(V v, uint32_t deep) const {
    if (const auto bits = float_bits(v)) return (*bits & 0x7FFFFFFF) <= 0x7F800000;
    if (v.kind != V::Inst || deep == 0) return false;
    const Op& op = insts_[v.i].op;
    if (types_[insts_[v.i].ty.id].kind != TypeDef::Float) return false;
    switch (op.kind) {
    case Op::Bin:
        // (0 less a value is only its sign changed)
        return !(Bin(op.code) == Bin::Sub && float_bits(op.a) && (*float_bits(op.a) & 0x7FFFFFFF) == 0);
    case Op::Cast: return Cast(op.code) == Cast::UiToFp || Cast(op.code) == Cast::SiToFp;
    case Op::Select: return worked_out(op.b, deep - 1) && worked_out(op.c, deep - 1);
    case Op::Call: {
        // Unary operations but the size of a value (6), and the multiply-add.
        const auto code = dx_code(v.i);
        return code && (*code == 7 || (*code >= 12 && *code <= 13) || (*code >= 21 && *code <= 29) || *code == 46);
    }
    default: return false;
    }
}

std::optional<uint32_t> Module::float_bits(V v) const {
    for (int n = 0; n < 4; ++n) {
        if (v.kind == V::Const) {
            const auto& [ty, c] = consts_[v.i];
            const TypeDef& t = types_[ty.id];
            if (t.kind == TypeDef::Float && c.kind == Const::Float) return uint32_t(c.x);
            if (t.kind == TypeDef::Int && t.n == 32 && c.kind == Const::Int) return uint32_t(c.x);
            return std::nullopt;
        }
        if (v.kind != V::Inst) return std::nullopt;
        const Op& op = insts_[v.i].op;
        if (op.kind != Op::Cast || Cast(op.code) != Cast::Bitcast) return std::nullopt;
        v = op.a;
    }
    return std::nullopt;
}

struct PcForms {
    Module& m;
    // The most each instruction's value can be, where shown.
    std::unordered_map<uint32_t, std::optional<uint32_t>> bounds;

    // ---- what a value is

    const Op* op_of(V v) const { return v.kind == V::Inst ? &m.insts_[v.i].op : nullptr; }
    bool is_i32(V v) const { return m.int_bits(m.type_of(v)) == 32u; }
    bool is_f32(V v) const { return m.types_[m.type_of(v).id].kind == TypeDef::Float; }

    // `v` at tail of casts of seeds that rock and home.
    V plain(V v) const {
        for (int n = 0; n < 8; ++n) {
            const Op* a = op_of(v);
            if (!a || a->kind != Op::Cast || Cast(a->code) != Cast::Bitcast) return v;
            const Op* b = op_of(a->a);
            if (!b || b->kind != Op::Cast || Cast(b->code) != Cast::Bitcast) return v;
            if (m.type_of(b->a) != m.type_of(v)) return v;
            v = b->a;
        }
        return v;
    }

    std::optional<std::pair<V, V>> bin(V v, Bin code) const {
        v = plain(v);
        const Op* op = op_of(v);
        if (!op || op->kind != Op::Bin || Bin(op->code) != code) return std::nullopt;
        return std::pair{plain(op->a), plain(op->b)};
    }

    // The code and operands of a call of one of the host's operations.
    const Op* call(V v, std::string_view name, int64_t code) const {
        const Op* op = op_of(plain(v));
        if (!op || op->kind != Op::Call || m.funcs_[op->n].name != name || op->args.empty()) return nullptr;
        const auto k = m.word_k(op->args[0]);
        return k && int64_t(*k) == code ? op : nullptr;
    }

    // ---- the most a value can be

    std::optional<uint32_t> most(V v, int deep = DEEP) {
        if (const auto k = m.int_k(v)) return k->first <= 32 ? std::optional(uint32_t(k->second)) : std::nullopt;
        if (v.kind != V::Inst || deep == 0) return std::nullopt;
        const auto bits = m.int_bits(m.type_of(v));
        if (!bits || *bits > 32) return std::nullopt;
        if (const auto e = bounds.find(v.i); e != bounds.end()) return e->second;
        const auto out = work_out(m.insts_[v.i].op, deep - 1);
        bounds.emplace(v.i, out);
        return out;
    }

    static std::optional<uint32_t> lower(std::optional<uint32_t> a, std::optional<uint32_t> b) {
        if (a && b) return std::min(*a, *b);
        return a ? a : b;
    }

    std::optional<uint32_t> work_out(const Op& op, int deep) {
        if (op.kind == Op::Bin) {
            const auto kb = m.word_k(op.b);
            switch (Bin(op.code)) {
            case Bin::And: return lower(most(op.a, deep), most(op.b, deep));
            case Bin::Or: case Bin::Xor: {
                const auto a = most(op.a, deep), b = most(op.b, deep);
                if (!a || !b) return std::nullopt;
                const uint32_t any = *a | *b;
                return any == 0 ? 0 : uint32_t(~0u >> std::countl_zero(any));
            }
            case Bin::Add: {
                const auto a = most(op.a, deep), b = most(op.b, deep);
                if (!a || !b || uint64_t(*a) + *b > UINT32_MAX) return std::nullopt;
                return *a + *b;
            }
            case Bin::Mul: {
                const auto a = most(op.a, deep), b = most(op.b, deep);
                if (!a || !b || uint64_t(*a) * *b > UINT32_MAX) return std::nullopt;
                return *a * *b;
            }
            case Bin::Shl: {
                const auto a = most(op.a, deep);
                if (!a || !kb || *kb >= 32 || (uint64_t(*a) << *kb) > UINT32_MAX) return std::nullopt;
                return *a << *kb;
            }
            case Bin::LShr: {
                const auto a = most(op.a, deep);
                if (!kb || *kb >= 32) return a;
                return a.value_or(UINT32_MAX) >> *kb;
            }
            case Bin::UDiv:
                if (!kb || *kb == 0) return std::nullopt;
                return most(op.a, deep).value_or(UINT32_MAX) / *kb;
            case Bin::URem:
                if (!kb || *kb == 0) return std::nullopt;
                return lower(most(op.a, deep), *kb - 1);
            default: return std::nullopt;
            }
        }
        if (op.kind == Op::Cast) {
            if (Cast(op.code) == Cast::ZExt) {
                const auto from = m.int_bits(m.type_of(op.a));
                if (!from) return std::nullopt;
                return lower(most(op.a, deep), *from < 32 ? std::optional((1u << *from) - 1) : std::nullopt);
            }
            if (Cast(op.code) == Cast::Bitcast) return most(op.a, deep);
            return std::nullopt;
        }
        if (op.kind == Op::Select) {
            const auto a = most(op.b, deep), b = most(op.c, deep);
            if (!a || !b) return std::nullopt;
            return std::max(*a, *b);
        }
        if (op.kind == Op::Call && !op.args.empty()) {
            const auto code = m.word_k(op.args[0]);
            if (!code) return std::nullopt;
            const std::string_view name = m.funcs_[op.n].name;
            if (name == "dx.op.binary.i32" && op.args.size() == 3) {
                const auto a = most(op.args[1], deep), b = most(op.args[2], deep);
                if (*code == UMIN) return lower(a, b);
                if (*code == UMAX && a && b) return std::max(*a, *b);
                return std::nullopt;
            }
            if (name == "dx.op.tertiary.i32" && *code == UBFE && op.args.size() == 4) {
                const auto width = m.word_k(op.args[1]);
                if (!width || (*width & 31) == 0) return std::nullopt;
                return (1u << (*width & 31)) - 1;
            }
            // The program's own group and wave, or Direct3D's limits: 65,535 groups, 1,024 threads a
            // group and 128 lanes.
            const auto& g = m.group_threads;
            const auto way = op.args.size() == 2 ? m.word_k(op.args[1]) : std::nullopt;
            const uint32_t along = way && *way < 3 && g[*way] ? g[*way] : 1024;
            if (name == "dx.op.threadId.i32" && *code == THREAD_ID) return 65'535u * along + (along - 1);
            if (name == "dx.op.groupId.i32" && *code == GROUP_ID) return 65'535u;
            if (name == "dx.op.threadIdInGroup.i32" && *code == THREAD_IN_GROUP) return along - 1;
            if (name == "dx.op.flattenedThreadIdInGroup.i32" && *code == FLAT_IN_GROUP)
                return (g[0] ? g[0] * g[1] * g[2] : 1024) - 1;
            if (name == "dx.op.waveGetLaneIndex" && *code == LANE_INDEX) return (m.wave_lanes ? m.wave_lanes : 128) - 1;
        }
        return std::nullopt;
    }

    bool not_zero(V v, int deep = 6) const {
        if (const auto k = m.word_k(v)) return *k != 0;
        const Op* op = op_of(v);
        if (!op || deep == 0) return false;
        if (op->kind == Op::Bin && Bin(op->code) == Bin::Or) return not_zero(op->a, deep - 1) || not_zero(op->b, deep - 1);
        if (op->kind == Op::Select) return not_zero(op->b, deep - 1) && not_zero(op->c, deep - 1);
        if (const Op* up = call(v, "dx.op.binary.i32", UMAX); up && up->args.size() == 3)
            return not_zero(up->args[1], deep - 1) || not_zero(up->args[2], deep - 1);
        return false;
    }

    // ---- the divide

    struct Divide {
        V x{}, y{}, q0{}, r0{};  // numerator, denominator, first quotient and remainder
        bool operator==(const Divide&) const = default;
    };

    std::optional<std::pair<V, V>> upper_half(V v) const {
        const Op* e = op_of(plain(v));
        if (!e || e->kind != Op::Extract || e->n != 0) return std::nullopt;
        const Op* both = call(e->a, "dx.op.binaryWithTwoOuts.i32", UMUL);
        if (!both || both->args.size() != 3) return std::nullopt;
        return std::pair{plain(both->args[1]), plain(both->args[2])};
    }

    // Of an operation on two values in either order, the one beside `known`.
    static std::optional<V> beside(const std::pair<V, V>& p, V known) {
        if (p.first == known) return p.second;
        if (p.second == known) return p.first;
        return std::nullopt;
    }

    // y where `z0` is fptoui((2^32 - 512) * (1 / uitofp(y))), the product with
    // the legacy multiply's zero test or without: the reciprocal of a number
    // below 2^32 is not 0.
    std::optional<V> estimate(V z0) const {
        const Op* to = op_of(plain(z0));
        if (!to || to->kind != Op::Cast || Cast(to->code) != Cast::FpToUi || !is_i32(z0)) return std::nullopt;
        V scaled = plain(to->a);
        std::optional<V> tested;
        if (const Op* sel = op_of(scaled); sel && sel->kind == Op::Select) {
            const Op* test = op_of(sel->a);
            if (!test || test->kind != Op::Cmp || test->code != pred::OEQ) return std::nullopt;
            if (m.float_bits(test->b) != 0u || m.float_bits(sel->b) != 0u) return std::nullopt;
            tested = plain(test->a);
            scaled = plain(sel->c);
        }
        const Op* mul = op_of(scaled);
        if (!mul || mul->kind != Op::Bin || Bin(mul->code) != Bin::Mul || !is_f32(scaled)) return std::nullopt;
        V rcp{};
        if (m.float_bits(mul->a) == ESTIMATE_SCALE) rcp = plain(mul->b);
        else if (m.float_bits(mul->b) == ESTIMATE_SCALE) rcp = plain(mul->a);
        else return std::nullopt;
        if (tested && *tested != rcp) return std::nullopt;
        const Op* over = op_of(rcp);
        if (!over || over->kind != Op::Bin || Bin(over->code) != Bin::SDiv || !is_f32(rcp)) return std::nullopt;
        if (m.float_bits(over->a) != ONE) return std::nullopt;
        const Op* from = op_of(plain(over->b));
        if (!from || from->kind != Op::Cast || Cast(from->code) != Cast::UiToFp) return std::nullopt;
        const V y = plain(from->a);
        return is_i32(y) ? std::optional(y) : std::nullopt;
    }

    // Whether the program writes a buffer (asked for by divides() and one_answer()): where it
    // does not, a read at one place in one buffer has one value.
    bool stores = true;
    // Whether every lane that runs `block` has the same value in `v`: all it is
    // made from is the same for the wave, however long the way back is.
    bool same_in_wave(V v, const std::vector<uint32_t>& home, uint32_t block) const {
        if (v.kind == V::Const) return true;
        if (v.kind != V::Inst) return false;
        std::vector<uint32_t> todo{v.i};
        std::unordered_set<uint32_t> seen{v.i};
        while (!todo.empty()) {
            const uint32_t i = todo.back();
            todo.pop_back();
            const Op& op = m.insts_[i].op;
            if (op.kind == Op::Call) {
                if (op.args.empty()) return false;
                const std::string_view name = m.funcs_[op.n].name;
                // (read from the first of the lanes that run this block)
                if (name.starts_with("dx.op.waveReadLaneFirst")) {
                    if (home[i] != block) return false;
                    continue;
                }
                const bool same_for_same = name == "dx.op.groupId.i32" || name.starts_with("dx.op.cbufferLoadLegacy") ||
                                           name.starts_with("dx.op.createHandleFromBinding") ||
                                           name == "dx.op.createHandleFromHeap" || name == "dx.op.annotateHandle" ||
                                           name == "dx.op.binary.i32" || name == "dx.op.tertiary.i32" ||
                                           m.fixed_read(i, false) ||
                                           (name.starts_with("dx.op.rawBufferLoad") && !stores);
                if (!same_for_same) return false;
            } else if (op.kind != Op::Bin && op.kind != Op::Cast && op.kind != Op::Cmp && op.kind != Op::Select &&
                       op.kind != Op::Extract) {
                return false;
            }
            for_each_operand(op, [&](V x) {
                if (x.kind == V::Inst && seen.insert(x.i).second) todo.push_back(x.i);
            });
        }
        return true;
    }

    // A question to the wave about a value every lane that asks holds alike:
    // its first lane's, one lane's, the least, the most, all their bits, any
    // or every one's yes. Each is the value itself. (A sum is not, nor the
    // least and most of numbers with a fraction, which the host may write in
    // another form.) Not in the forms for AMD's compiler, whose heap indices
    // are such questions on purpose.
    bool one_answer() {
        static const bool on = switch_on("VICIOUS_STEP_I13");
        if (!on || amd_forms()) return false;
        const auto asks = [&](uint32_t i) {
            const Op& op = m.insts_[i].op;
            return op.kind == Op::Call && op.args.size() > 1 && m.funcs_[op.n].name.starts_with("dx.op.wave");
        };
        // (Window hole picked with warning that fingers may differ, when they never do.)
        const auto warns = [&](uint32_t i) {
            const Op& op = m.insts_[i].op;
            return op.kind == Op::Call && op.args.size() == 4 && m.int_value(op.args[3]).value_or(0) != 0 &&
                   m.funcs_[op.n].name == "dx.op.createHandleFromHeap";
        };
        bool any = false;
        std::vector<uint32_t> home(m.insts_.size(), UINT32_MAX);
        for (uint32_t b = 0; b < m.blocks_.size(); ++b)
            for (const uint32_t i : m.blocks_[b].body) {
                home[i] = b;
                any |= asks(i) || warns(i);
            }
        if (!any) return false;
        stores = m.stores_to_buffers();
        const V alike = m.bool_(false);
        bool changed = false;
        for (size_t b = 0; b < m.blocks_.size(); ++b)
            for (const uint32_t i : m.blocks_[b].body) {
                if (warns(i) && same_in_wave(m.insts_[i].op.args[1], home, uint32_t(b))) {
                    m.insts_[i].op.args[3] = alike;
                    changed = true;
                    g_forms[6].fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                if (!asks(i)) continue;
                const Op& op = m.insts_[i].op;
                const std::string_view name = m.funcs_[op.n].name;
                const auto kind = op.args.size() > 2 ? m.int_k(op.args[2]) : std::nullopt;
                const bool one = name.starts_with("dx.op.waveReadLaneFirst.") || name.starts_with("dx.op.waveReadLaneAt.") ||
                                 name == "dx.op.waveAnyTrue" || name == "dx.op.waveAllTrue" ||
                                 (name == "dx.op.waveActiveOp.i32" && kind && (kind->second == 2 || kind->second == 3)) ||
                                 (name == "dx.op.waveActiveBit.i32" && kind && kind->second < 2);
                const V x = one ? op.args[1] : V{};
                if (!one || m.type_of(x) != m.insts_[i].ty || !same_in_wave(x, home, uint32_t(b))) continue;
                m.insts_[i].op = itself(x);
                changed = true;
            }
        return changed;
    }

    // y where `z` is the refined estimate z0 + upper(z0 * (-y * z0)).
    std::optional<V> refined(V z, const std::vector<uint32_t>& home) const {
        const auto sum = bin(z, Bin::Add);
        if (!sum) return std::nullopt;
        for (const auto& [z0, high] : {*sum, std::pair{sum->second, sum->first}}) {
            V first = z0;
            bool read = false;
            // A divide of the scalar unit reads its estimate from the first lane.
            if (const Op* lane = call(z0, "dx.op.waveReadLaneFirst.i32", FIRST_LANE); lane && lane->args.size() == 2) {
                first = plain(lane->args[1]);
                read = true;
            }
            const auto y = estimate(first);
            if (!y) continue;
            if (read && (z0.kind != V::Inst || !same_in_wave(*y, home, home[z0.i]))) continue;
            const auto halves = upper_half(high);
            if (!halves) continue;
            const auto t = beside(*halves, z0);
            if (!t) continue;
            const auto product = bin(*t, Bin::Mul);
            if (!product) continue;
            const auto neg = beside(*product, z0);
            if (!neg) continue;
            const auto minus = bin(*neg, Bin::Sub);
            if (!minus || m.word_k(minus->first) != 0u || minus->second != *y) continue;
            return y;
        }
        return std::nullopt;
    }

    const std::vector<uint32_t>* homes = nullptr;

    std::optional<std::pair<V, V>> first_quotient(V q0) const {
        const auto halves = upper_half(q0);
        if (!halves) return std::nullopt;
        for (const auto& [x, z] : {*halves, std::pair{halves->second, halves->first}})
            if (const auto y = refined(z, *homes); y && is_i32(x)) return std::pair{x, *y};
        return std::nullopt;
    }

    // The divide whose first remainder x - q0 * y is `r0`.
    std::optional<Divide> first_remainder(V r0) const {
        const auto sub = bin(r0, Bin::Sub);
        if (!sub) return std::nullopt;
        const auto product = bin(sub->second, Bin::Mul);
        if (!product) return std::nullopt;
        for (const auto& [q0, y] : {*product, std::pair{product->second, product->first}})
            if (first_quotient(q0) == std::pair{sub->first, y}) return Divide{sub->first, y, q0, plain(r0)};
        return std::nullopt;
    }

    // One correction: `taken` where the remainder reaches the divisor, `kept`
    // where it does not, and the two values compared.
    struct Step {
        V taken{}, kept{}, remainder{}, divisor{};
    };
    std::optional<Step> step(V v) const {
        const Op* sel = op_of(plain(v));
        if (!sel || sel->kind != Op::Select) return std::nullopt;
        const Op* cmp = op_of(sel->a);
        if (!cmp || cmp->kind != Op::Cmp) return std::nullopt;
        const V a = plain(cmp->a), b = plain(cmp->b), t = plain(sel->b), f = plain(sel->c);
        switch (cmp->code) {
        case pred::IUGE: return Step{t, f, a, b};
        case pred::IULE: return Step{t, f, b, a};
        case pred::IULT: return Step{f, t, a, b};
        case pred::IUGT: return Step{f, t, b, a};
        default: return std::nullopt;
        }
    }

    bool one_more(V v, V than) const {
        const auto sum = bin(v, Bin::Add);
        return sum && ((sum->first == than && m.word_k(sum->second) == 1u) ||
                       (sum->second == than && m.word_k(sum->first) == 1u));
    }

    // The divide whose remainder after the first correction is `r1`.
    std::optional<Divide> second_remainder(V r1) const {
        const auto s = step(r1);
        if (!s) return std::nullopt;
        const auto d = first_remainder(s->kept);
        if (!d || s->remainder != d->r0 || s->divisor != d->y) return std::nullopt;
        if (bin(s->taken, Bin::Sub) != std::pair{d->r0, d->y}) return std::nullopt;
        return d;
    }

    // The divide whose quotient after the first correction is `q1`.
    std::optional<Divide> second_quotient(V q1) const {
        const auto s = step(q1);
        if (!s || !one_more(s->taken, s->kept)) return std::nullopt;
        const auto d = first_remainder(s->remainder);
        if (!d || d->q0 != s->kept || d->y != s->divisor) return std::nullopt;
        return d;
    }

    // The divide `v` is the last quotient (true) or remainder (false) of.
    std::optional<std::pair<Divide, bool>> divide(V v) const {
        if (!is_i32(v)) return std::nullopt;
        const auto s = step(v);
        if (!s) return std::nullopt;
        if (one_more(s->taken, s->kept)) {
            const auto d = second_quotient(s->kept);
            if (!d || s->divisor != d->y || second_remainder(s->remainder) != d) return std::nullopt;
            return std::pair{*d, true};
        }
        const auto d = second_remainder(s->kept);
        if (!d || s->remainder != s->kept || s->divisor != d->y) return std::nullopt;
        if (bin(s->taken, Bin::Sub) != std::pair{s->kept, d->y}) return std::nullopt;
        return std::pair{*d, false};
    }

    static Op bin_op(Bin code, V a, V b) {
        Op op;
        op.kind = Op::Bin;
        op.code = uint8_t(code);
        op.a = a;
        op.b = b;
        return op;
    }
    static Op same(V x, V zero) { return bin_op(Bin::Or, x, zero); }

    bool divides() {
        std::vector<uint32_t> home(m.insts_.size(), UINT32_MAX);
        bool scaled = false;
        for (uint32_t b = 0; b < m.blocks_.size(); ++b)
            for (const auto* list : {&m.blocks_[b].phis, &m.blocks_[b].body})
                for (const uint32_t i : *list) {
                    home[i] = b;
                    const Op& op = m.insts_[i].op;
                    scaled |= op.kind == Op::Bin && Bin(op.code) == Bin::Mul &&
                              (m.float_bits(op.a) == ESTIMATE_SCALE || m.float_bits(op.b) == ESTIMATE_SCALE);
                }
        if (!scaled) return false;
        homes = &home;
        stores = m.stores_to_buffers();
        struct Found {
            size_t block;
            uint32_t inst;
            Divide d;
            bool quotient;
        };
        std::vector<Found> found;
        for (size_t b = 0; b < m.blocks_.size(); ++b)
            for (const uint32_t i : m.blocks_[b].body)
                if (m.insts_[i].op.kind == Op::Select)
                    if (const auto d = divide(V::inst(i)))
                        if (m.word_k(d->first.y) != 0u) found.push_back({b, i, d->first, d->second});
        homes = nullptr;
        if (found.empty()) return false;
        const Ty i32t = m.int_(32), i1 = m.int_(1);
        const uint32_t umax = m.dx_func("binary.i32", Attr::ReadNone, i32t, {i32t, i32t});
        const V zero = m.i32(0), one = m.i32(1), two = m.i32(2), code = m.i32(uint32_t(UMAX));
        for (const Found& f : found) {
            const Bin how = f.quotient ? Bin::UDiv : Bin::URem;
            g_forms[0].fetch_add(1, std::memory_order_relaxed);
            if (not_zero(f.d.y)) {
                m.insts_[f.inst].op = bin_op(how, f.d.x, f.d.y);
                continue;
            }
            // (Not `select(y == 0, 1, y)` for the divisor: under the outer
            // select a compiler may read that as y and take y for nonzero.)
            std::vector<uint32_t> fresh;
            auto compare = [&](V a, V b) {
                Op op;
                op.kind = Op::Cmp;
                op.code = pred::EQ;
                op.a = a;
                op.b = b;
                return m.make(fresh, i1, std::move(op));
            };
            auto pick = [&](V c, V t, V e) {
                Op op;
                op.kind = Op::Select;
                op.a = c;
                op.b = t;
                op.c = e;
                return op;
            };
            const V by_zero = compare(f.d.y, zero);
            Op raised;
            raised.kind = Op::Call;
            raised.n = umax;
            raised.args = {code, f.d.y, one};
            const V safe = m.make(fresh, i32t, std::move(raised));
            const V divided = m.make(fresh, i32t, bin_op(how, f.d.x, safe));
            V console = f.d.x;
            if (f.quotient) {
                const V none = compare(f.d.x, zero);
                const V next = m.make(fresh, i32t, bin_op(Bin::Add, f.d.x, one));
                console = m.make(fresh, i32t, pick(none, two, next));
            }
            m.insts_[f.inst].op = pick(by_zero, console, divided);
            auto& body = m.blocks_[f.block].body;
            body.insert(std::find(body.begin(), body.end(), f.inst), fresh.begin(), fresh.end());
        }
        return true;
    }

    // `x` as an operation, for the folding to leave out.
    static Op itself(V x) {
        Op op;
        op.kind = Op::Cast;
        op.code = uint8_t(Cast::Bitcast);
        op.a = x;
        return op;
    }

    // ---- the masks

    bool masks() {
        bool changed = false;
        const V zero = m.i32(0);
        for (Block& b : m.blocks_)
            for (const uint32_t i : b.body) {
                const V v = V::inst(i);
                if (!is_i32(v)) continue;
                const Op op = m.insts_[i].op;
                if (op.kind == Op::Bin && (Bin(op.code) == Bin::LShr || Bin(op.code) == Bin::AShr)) {
                    const Op* up = op_of(op.a);
                    const auto by = m.word_k(op.b);
                    if (!up || !by || *by == 0 || *by >= 32 || up->kind != Op::Bin || Bin(up->code) != Bin::Shl ||
                        m.word_k(up->b) != by)
                        continue;
                    const V x = up->a;
                    const bool is_signed = Bin(op.code) == Bin::AShr;
                    const uint32_t field = ~0u >> *by;
                    const auto top = most(x);
                    if (top && *top <= (is_signed ? field >> 1 : field)) {
                        m.insts_[i].op = same(x, zero);
                        g_forms[1].fetch_add(1, std::memory_order_relaxed);
                    } else if (!is_signed) {
                        m.insts_[i].op = bin_op(Bin::And, x, m.i32(field));
                        g_forms[2].fetch_add(1, std::memory_order_relaxed);
                    } else {
                        continue;
                    }
                    changed = true;
                } else if (op.kind == Op::Bin && Bin(op.code) == Bin::And) {
                    // (paw print of low seeds just: full belly four pebbles of step count stay.)
                    const auto ka = m.word_k(op.a), kb = m.word_k(op.b);
                    if (ka.has_value() == kb.has_value()) continue;
                    const uint32_t k = ka ? *ka : *kb;
                    const V x = ka ? op.b : op.a;
                    if (k == 0 || (k & (k + 1)) != 0) continue;
                    const auto top = most(x);
                    if (!top || *top > k) continue;
                    m.insts_[i].op = same(x, zero);
                    g_forms[1].fetch_add(1, std::memory_order_relaxed);
                    changed = true;
                } else if (const Op* field = call(v, "dx.op.tertiary.i32", UBFE); field && field->args.size() == 4) {
                    const auto width = m.word_k(field->args[1]), from = m.word_k(field->args[2]);
                    const V x = field->args[3];
                    if (!width || !from || *width == 0 || *width >= 32 || *from != 0) continue;
                    const uint32_t k = (1u << *width) - 1;
                    const auto top = most(x);
                    const bool fits = top && *top <= k;
                    m.insts_[i].op = fits ? same(x, zero) : bin_op(Bin::And, x, m.i32(k));
                    g_forms[fits ? 1 : 2].fetch_add(1, std::memory_order_relaxed);
                    changed = true;
                }
            }
        return changed;
    }

    // ---- the addresses past a view's shift

    // Whether `v` is the bytes a raw view begins early by (Lower::listed_shift):
    // read from the host's list, or for a view inside the heap its place there.
    // Never more than CONSTANTS_REACH.
    bool view_shift(V v) const {
        const Op* op = op_of(plain(v));
        // (the list is read as a float, its bits taken)
        if (op && op->kind == Op::Cast && Cast(op->code) == Cast::Bitcast) op = op_of(op->a);
        if (op && op->kind == Op::Select) {
            const auto place = bin(op->b, Bin::Shl);
            return place && m.word_k(place->second) == 4u && view_shift(op->c);
        }
        // (cut out of grunt word of list: Lower::listed_shift)
        if (const auto cut = bin(v, Bin::And); cut && m.word_k(cut->second) == LISTED_SHIFT) return true;
        if (!op || op->kind != Op::Extract || op->n != 0) return false;
        const Op* read = op_of(op->a);
        if (!read || read->kind != Op::Call || m.funcs_[read->n].name != "dx.op.rawBufferLoad.f32") return false;
        const Op* handle = op_of(read->args[1]);
        if (!handle || handle->kind != Op::Call || m.funcs_[handle->n].name != "dx.op.annotateHandle") return false;
        const Op* bound = op_of(handle->args[1]);
        if (!bound || bound->kind != Op::Call || m.funcs_[bound->n].name != "dx.op.createHandleFromBinding") return false;
        const V bind = bound->args[1];
        if (bind.kind != V::Const) return false;
        const auto& of = m.consts_[bind.i].second.of;
        return of.size() == 4 && m.consts_[of[0]].second.x == SLOT_SHIFTS && m.consts_[of[2]].second.x == ROOT_CBV_SPACE &&
               m.consts_[of[3]].second.x == 0;
    }

    // A read through such a view is at the lower of `off + shift` (`off` where
    // that wraps) and a bound L. With the shift at most L that is the lower of
    // `off` and `L - shift`, plus the shift: up to L - shift both are the sum;
    // past it the sum is past L or wraps, where `off` itself is past L, and
    // both are L. `L - shift` is worked out once, right behind the shift. An
    // `off` that is a number no greater than L less the most a shift can be is
    // never past it: the sum alone.
    bool addresses() {
        struct Found {
            size_t block;
            uint32_t inst;
            V off, shift;
            uint32_t most;
        };
        std::vector<Found> found;
        bool sums = false;
        std::unordered_map<uint32_t, size_t> home;  // by a shift, its block
        for (size_t b = 0; b < m.blocks_.size(); ++b)
            for (const uint32_t i : m.blocks_[b].body) {
                const Op* low = call(V::inst(i), "dx.op.binary.i32", UMIN);
                if (!low || low->args.size() != 3) continue;
                const auto most = m.word_k(low->args[2]);
                const Op* pick = op_of(low->args[1]);
                if (!most || *most < CONSTANTS_REACH || !pick || pick->kind != Op::Select) continue;
                const Op *wraps = op_of(pick->a), *sum = op_of(pick->c);
                if (!wraps || wraps->kind != Op::Cmp || wraps->code != pred::IULT || wraps->a != pick->c) continue;
                if (!sum || sum->kind != Op::Bin || Bin(sum->code) != Bin::Add) continue;
                const V off = pick->b, shift = wraps->b;
                if (!(sum->a == off && sum->b == shift) && !(sum->a == shift && sum->b == off)) continue;
                if (shift.kind != V::Inst || !view_shift(shift)) continue;
                if (const auto top = this->most(off); top && *top <= *most - CONSTANTS_REACH) {
                    const Op alone = *sum;
                    m.insts_[i].op = alone;
                    g_forms[4].fetch_add(1, std::memory_order_relaxed);
                    sums = true;
                    continue;
                }
                found.push_back({b, i, off, shift, *most});
                home.emplace(shift.i, SIZE_MAX);
            }
        if (found.empty()) return sums;
        for (size_t b = 0; b < m.blocks_.size(); ++b)
            for (const auto* list : {&m.blocks_[b].phis, &m.blocks_[b].body})
                for (const uint32_t i : *list)
                    if (const auto at = home.find(i); at != home.end()) at->second = b;
        const Ty i32t = m.int_(32);
        const uint32_t binary = m.dx_func("binary.i32", Attr::ReadNone, i32t, {i32t, i32t});
        const V code = m.i32(uint32_t(UMIN));
        std::map<std::pair<uint32_t, uint32_t>, V> rooms;  // by shift and bound
        for (const Found& f : found) {
            auto [room, fresh_one] = rooms.try_emplace({f.shift.i, f.most});
            if (fresh_one) {
                std::vector<uint32_t> fresh;
                room->second = m.make(fresh, i32t, bin_op(Bin::Sub, m.i32(f.most), f.shift));
                auto& body = m.blocks_[home.at(f.shift.i)].body;
                const auto at = std::find(body.begin(), body.end(), f.shift.i);
                body.insert(at == body.end() ? body.begin() : at + 1, fresh.begin(), fresh.end());
            }
            std::vector<uint32_t> fresh;
            Op low;
            low.kind = Op::Call;
            low.n = binary;
            low.args = {code, f.off, room->second};
            const V within = m.make(fresh, i32t, std::move(low));
            m.insts_[f.inst].op = bin_op(Bin::Add, within, f.shift);
            auto& body = m.blocks_[f.block].body;
            body.insert(std::find(body.begin(), body.end(), f.inst), fresh.begin(), fresh.end());
            g_forms[4].fetch_add(1, std::memory_order_relaxed);
        }
        return true;
    }

    // ---- the bounds

    bool within() {
        bool changed = false;
        const V zero = m.i32(0);
        for (Block& b : m.blocks_)
            for (const uint32_t i : b.body) {
                const Op* low = call(V::inst(i), "dx.op.binary.i32", UMIN);
                if (!low || low->args.size() != 3) continue;
                const auto ka = m.word_k(low->args[1]), kb = m.word_k(low->args[2]);
                if (ka.has_value() == kb.has_value()) continue;
                const V x = ka ? low->args[2] : low->args[1];
                const auto top = most(x);
                if (!top || *top > (ka ? *ka : *kb)) continue;
                m.insts_[i].op = same(x, zero);
                g_forms[3].fetch_add(1, std::memory_order_relaxed);
                changed = true;
            }
        return changed;
    }

    // The bits an integer of up to 32 bits may have set.
    uint32_t may(V v, int deep = 6) const {
        if (const auto k = m.word_k(v)) return *k;
        const Op* op = op_of(v);
        if (!op || deep == 0) return ~0u;
        if (op->kind == Op::Select) return may(op->b, deep - 1) | may(op->c, deep - 1);
        if (op->kind == Op::Cast && Cast(op->code) == Cast::ZExt) {
            const auto from = m.int_bits(m.type_of(op->a));
            return from && *from < 32 ? (1u << *from) - 1 : ~0u;
        }
        if (op->kind != Op::Bin) return ~0u;
        const auto k = m.word_k(op->b);
        switch (Bin(op->code)) {
        case Bin::And: return may(op->a, deep - 1) & may(op->b, deep - 1);
        case Bin::Or: case Bin::Xor: return may(op->a, deep - 1) | may(op->b, deep - 1);
        case Bin::Shl: return k && *k < 32 ? may(op->a, deep - 1) << *k : ~0u;
        case Bin::LShr: return k && *k < 32 ? may(op->a, deep - 1) >> *k : ~0u;
        default: return ~0u;
        }
    }

    // What a half put into one end of a register and taken out again goes
    // through (masks, shifts and the other end or'ed in) passed over: each step
    // takes the value itself wherever the bits it keeps are the same.
    bool halves() {
        const Ty i32t = m.int_(32), i16t = m.int_(16);
        const V zero = m.i32(0);
        bool changed = false;
        // The value whose bits in `want` are those of `v`.
        const auto past = [&](V v, uint32_t want) {
            for (int n = 0; n < 8; ++n) {
                const Op* x = op_of(v);
                if (!x || x->kind != Op::Bin) break;
                if (Bin(x->code) == Bin::Or) {
                    if ((may(x->a) & want) == 0) v = x->b;
                    else if ((may(x->b) & want) == 0) v = x->a;
                    else break;
                } else if (Bin(x->code) == Bin::And) {
                    const auto k = m.word_k(x->b);
                    if (!k || (*k & want) != want) break;
                    v = x->a;
                } else {
                    break;
                }
            }
            return v;
        };
        for (Block& b : m.blocks_)
            for (const uint32_t i : b.body) {
                const Op op = m.insts_[i].op;
                const Ty ty = m.insts_[i].ty;
                if (op.kind == Op::Cast && Cast(op.code) == Cast::Trunc && ty == i16t && m.type_of(op.a) == i32t) {
                    const V a = past(op.a, 0xFFFF);
                    if (a == op.a) continue;
                    m.insts_[i].op.a = a;
                } else if (op.kind == Op::Bin && ty == i32t) {
                    const auto k = m.word_k(op.b);
                    if (!k) continue;
                    const Bin code = Bin(op.code);
                    if (code == Bin::And) {
                        const V a = past(op.a, *k);
                        if ((may(a) & ~*k) == 0) m.insts_[i].op = same(a, zero);
                        else if (a != op.a) m.insts_[i].op.a = a;
                        else continue;
                    } else if ((code == Bin::LShr || code == Bin::Shl) && *k > 0 && *k < 32) {
                        const bool right = code == Bin::LShr;
                        const V a = past(op.a, right ? ~0u << *k : ~0u >> *k);
                        const Op* x = op_of(a);
                        if (right && x && x->kind == Op::Bin && Bin(x->code) == Bin::Shl && m.word_k(x->b) == k &&
                            (may(x->a) & ~(~0u >> *k)) == 0)
                            m.insts_[i].op = same(x->a, zero);
                        else if (a != op.a) m.insts_[i].op.a = a;
                        else continue;
                    } else {
                        continue;
                    }
                } else {
                    continue;
                }
                g_forms[5].fetch_add(1, std::memory_order_relaxed);
                changed = true;
            }
        return changed;
    }
};

bool Module::pc_forms() {
    PcForms p{*this, {}};
    const bool divided = p.divides();
    const bool answered = p.one_answer();
    return p.masks() || divided || answered;
}

std::optional<uint32_t> Module::most_of(V v) { return PcForms{*this, {}}.most(v); }

bool Module::drop_bounds() {
    PcForms p{*this, {}};
    const bool shorter = p.addresses();
    const bool passed = p.halves();
    return p.within() || shorter || passed;
}

}  // namespace vicious::shader::emit
