// Clean-up of a finished module before it is written. Every pass is exact:
// the module computes the same values with the same effects for every input.
// DEAD drops what nothing with an effect reads; FOLD does integer arithmetic
// on constants and removes identities; REUSE gives an instruction without an
// effect the result of an equal one above it; FACTS uses what a taken branch
// says about its condition; LOADS gives a read the result of the same read
// earlier in the block while nothing is stored, and joins neighbouring reads
// (join_reads.cpp); FIXED treats reads of buffers the program cannot change
// as values without an effect.
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "shader/emit/env.h"
#include "shader/emit/module.h"
#include "shader/ir/ir.h"

namespace vicious::shader::emit {

namespace {

// Host table slots and the root constant space (the shader side's layout).
constexpr uint64_t ROOT_CBV_SPACE = 1, SLOT_STRIDES = 255, SLOT_SHIFTS = 253, SLOT_TABLES = 252;

inline void mix(size_t& h, uint64_t v) { h ^= std::hash<uint64_t>{}(v) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); }

// What makes two instructions without an effect the same value.
struct Key {
    uint8_t kind = 0, code = 0;
    uint32_t n = 0;
    V a{}, b{}, c{};
    std::vector<V> args;
    bool operator==(const Key&) const = default;
};
struct KeyHash {
    size_t operator()(const Key& k) const {
        size_t h = k.kind;
        mix(h, k.code);
        mix(h, k.n);
        mix(h, k.a.packed());
        mix(h, k.b.packed());
        mix(h, k.c.packed());
        for (V v : k.args) mix(h, v.packed());
        return h;
    }
};
struct VHash {
    size_t operator()(V v) const { return std::hash<uint64_t>{}(v.packed()); }
};
struct CmpKey {
    uint8_t p;
    V a, b;
    bool operator==(const CmpKey&) const = default;
};
struct CmpHash {
    size_t operator()(const CmpKey& k) const {
        size_t h = k.p;
        mix(h, k.a.packed());
        mix(h, k.b.packed());
        return h;
    }
};
using JoinKey = std::vector<std::pair<size_t, V>>;
struct JoinHash {
    size_t operator()(const JoinKey& k) const {
        size_t h = k.size();
        for (const auto& [b, v] : k) {
            mix(h, b);
            mix(h, v.packed());
        }
        return h;
    }
};

struct Tree {
    std::vector<size_t> order;
    std::vector<std::vector<size_t>> children, preds;
};

struct Facts {
    std::unordered_map<V, bool, VHash> bits;
    std::unordered_map<CmpKey, bool, CmpHash> compares;
};
struct Learned {
    std::vector<V> bits;
    std::vector<CmpKey> compares;
};

uint8_t opposite(uint8_t p) {
    if (p <= 15) return uint8_t(15 - p);
    switch (p) {
    case pred::EQ: return pred::NE;
    case pred::NE: return pred::EQ;
    case pred::IUGT: return pred::IULE;
    case pred::IULE: return pred::IUGT;
    case pred::IUGE: return pred::IULT;
    case pred::IULT: return pred::IUGE;
    case pred::SGT: return pred::SLE;
    case pred::SLE: return pred::SGT;
    case pred::SGE: return pred::SLT;
    default: return pred::SGE;
    }
}

uint64_t mask(uint32_t bits) { return bits >= 64 ? ~uint64_t(0) : (uint64_t(1) << bits) - 1; }

int64_t as_signed(uint32_t bits, uint64_t x) {
    if (bits < 64 && (x >> (bits - 1) & 1) != 0) return int64_t(x | ~mask(bits));
    return int64_t(x);
}

V resolve(const std::vector<std::optional<V>>& repl, V v) {
    while (v.kind == V::Inst && repl[v.i]) v = *repl[v.i];
    return v;
}

std::string_view stripped(const std::string& name) {
    std::string_view n = name;
    if (n.starts_with("dx.op.")) n.remove_prefix(6);
    return n;
}

}  // namespace

Effect effect(const Func& f) {
    const std::string_view name = stripped(f.name);
    if (f.attr == Attr::ReadNone) return Effect::Pure;
    if (f.attr == Attr::ReadOnly) {
        if (name.starts_with("cbufferLoadLegacy") || name.starts_with("getDimensions")) return Effect::Pure;
        if (name.starts_with("wave")) return Effect::Lanes;
        return Effect::Reads;
    }
    if (name.starts_with("wave") || name.starts_with("quad")) return Effect::Lanes;
    return Effect::Writes;
}

void Module::optimise(uint32_t passes) {
    if (passes & (opt::FOLD | opt::REUSE | opt::FACTS | opt::LOADS | opt::FIXED)) {
        for (int round = 0; round < 4; ++round) {
            bool changed = merge(passes);
            if (passes & opt::FOLD) changed |= prune();
            if (!changed) break;
        }
        // The legacy multiplies made plain where the product is the same,
        // then one more round for what that leaves equal.
        if ((passes & opt::FOLD) && plain_muls()) {
            merge(passes);
            prune();
        }
        // The console's sequences made the host's operations.
        if ((passes & opt::FOLD) && pc_forms()) {
            merge(passes);
            prune();
        }
        // Neighbouring reads joined, once equal ones are one.
        if ((passes & opt::LOADS) && join_reads()) merge(passes);
        // Their offsets' bounds last: the joining knows an offset by its bound.
        if ((passes & opt::FOLD) && drop_bounds()) merge(passes);
    }
    if (amd_forms()) plain_branches();
    if (passes & opt::DEAD) {
        dedup_discards();
        drop_dead();
    }
}

bool Module::plain_branches() {
    bool changed = false;
    const auto negated = [&](V v) -> std::optional<V> {
        if (v.kind != V::Inst) return std::nullopt;
        const Op& op = insts_[v.i].op;
        if (op.kind != Op::Bin || emit::Bin(op.code) != emit::Bin::Xor) return std::nullopt;
        const std::pair<uint32_t, uint64_t> one{1, 1};
        if (int_k(op.b) == one) return op.a;
        if (int_k(op.a) == one) return op.b;
        return std::nullopt;
    };
    for (Block& b : blocks_) {
        if (!b.term || b.term->kind != Term::CondBr || b.term->t == b.term->f) continue;
        V cond = b.term->cond;
        size_t t = b.term->t, f = b.term->f;
        // (a block nothing reaches may define a value by itself)
        for (int k = 0; k < 64; ++k) {
            const auto inner = negated(cond);
            if (!inner) break;
            cond = *inner;
            std::swap(t, f);
            changed = true;
        }
        b.term = Term::cond_br(cond, t, f);
    }
    return changed;
}

std::vector<uint8_t> Module::heap_index_kinds() const {
    std::vector<uint8_t> kinds(insts_.size(), 0);
    for (const Block& b : blocks_)
        for (const uint32_t id : b.body) {
            const Op& op = insts_[id].op;
            if (op.kind != Op::Call || op.args.size() != 4 || op.args[1].kind != V::Inst ||
                !funcs_[op.n].name.starts_with("dx.op.createHandleFromHeap"))
                continue;
            const auto differs = int_k(op.args[3]);
            kinds[op.args[1].i] |= differs && differs->second != 0 ? 2 : 1;
        }
    return kinds;
}

// A pixel program's second discard of the same condition in one block does nothing (a lane
// discarded stays so), nor does a discard of false: both are dropped, every other call keeping
// its place among the program's side effects. Only pixel
// programs call discard.
bool Module::dedup_discards() {
    uint32_t discard = UINT32_MAX;
    for (uint32_t f = 0; f < funcs_.size(); ++f)
        if (funcs_[f].name == "dx.op.discard") {
            discard = f;
            break;
        }
    if (discard == UINT32_MAX) return false;
    bool changed = false;
    std::vector<V> seen;
    for (Block& b : blocks_) {
        seen.clear();
        const size_t before = b.body.size();
        std::erase_if(b.body, [&](uint32_t id) {
            const Op& op = insts_[id].op;
            if (op.kind != Op::Call || op.n != discard || op.args.size() != 2) return false;
            const V cond = op.args[1];
            if (int_k(cond) == std::pair<uint32_t, uint64_t>{1, 0}) return true;
            if (std::find(seen.begin(), seen.end(), cond) != seen.end()) return true;
            if (cond.kind == V::Inst) seen.push_back(cond);
            return false;
        });
        changed |= b.body.size() != before;
    }
    return changed;
}

std::vector<Effect> Module::effects() const {
    std::vector<Effect> out;
    out.reserve(funcs_.size());
    for (const Func& f : funcs_) out.push_back(effect(f));
    return out;
}

std::vector<bool> Module::reached() const {
    std::vector<bool> seen(blocks_.size(), false);
    if (blocks_.empty()) return seen;
    std::vector<size_t> stack{0};
    seen[0] = true;
    while (!stack.empty()) {
        const size_t b = stack.back();
        stack.pop_back();
        for (size_t s : successors(blocks_[b].term))
            if (!seen[s]) {
                seen[s] = true;
                stack.push_back(s);
            }
    }
    return seen;
}

std::optional<uint32_t> Module::int_bits(Ty ty) const {
    const TypeDef& t = types_[ty.id];
    if (t.kind == TypeDef::Int) return t.n;
    return std::nullopt;
}

std::optional<std::pair<uint32_t, uint64_t>> Module::int_k(V v) const {
    if (v.kind != V::Const) return std::nullopt;
    const auto& [ty, c] = consts_[v.i];
    if (c.kind != Const::Int) return std::nullopt;
    const auto bits = int_bits(ty);
    if (!bits) return std::nullopt;
    return std::pair{*bits, uint64_t(c.x) & mask(*bits)};
}

V Module::k(Ty ty, uint32_t bits, uint64_t x) { return int_const(ty, as_signed(bits, x & mask(bits))); }

std::optional<V> Module::simplify(uint32_t i, bool& changed) {
    const Ty ty = insts_[i].ty;
    const Op op = insts_[i].op;
    switch (op.kind) {
    case Op::Bin: {
        const auto bits = int_bits(ty);
        if (!bits) return std::nullopt;
        const auto kav = int_k(op.a), kbv = int_k(op.b);
        const std::optional<uint64_t> ka = kav ? std::optional(kav->second) : std::nullopt;
        const std::optional<uint64_t> kb = kbv ? std::optional(kbv->second) : std::nullopt;
        const uint64_t all = mask(*bits);
        const Bin b = Bin(op.code);
        if (ka && kb) {
            const uint64_t x = *ka, y = *kb;
            const bool shift_ok = y < *bits;
            uint64_t r;
            switch (b) {
            case Bin::Add: r = x + y; break;
            case Bin::Sub: r = x - y; break;
            case Bin::Mul: r = x * y; break;
            case Bin::And: r = x & y; break;
            case Bin::Or: r = x | y; break;
            case Bin::Xor: r = x ^ y; break;
            case Bin::Shl: if (!shift_ok) return std::nullopt; r = x << y; break;
            case Bin::LShr: if (!shift_ok) return std::nullopt; r = x >> y; break;
            case Bin::AShr: if (!shift_ok) return std::nullopt; r = uint64_t(as_signed(*bits, x) >> y); break;
            case Bin::UDiv: if (y == 0) return std::nullopt; r = x / y; break;
            case Bin::URem: if (y == 0) return std::nullopt; r = x % y; break;
            default: return std::nullopt;
            }
            return k(ty, *bits, r);
        }
        const V a = op.a, bv = op.b;
        auto is = [](std::optional<uint64_t> k, uint64_t v) { return k && *k == v; };
        if ((b == Bin::Add || b == Bin::Sub || b == Bin::Or || b == Bin::Xor || b == Bin::Shl || b == Bin::LShr ||
             b == Bin::AShr) && is(kb, 0))
            return a;
        if ((b == Bin::Add || b == Bin::Or || b == Bin::Xor) && is(ka, 0)) return bv;
        if ((b == Bin::Mul || b == Bin::UDiv) && is(kb, 1)) return a;
        if (b == Bin::Mul && is(ka, 1)) return bv;
        if ((b == Bin::Mul || b == Bin::And) && is(kb, 0)) return bv;
        if ((b == Bin::Mul || b == Bin::And) && is(ka, 0)) return a;
        if (b == Bin::And && is(kb, all)) return a;
        if (b == Bin::And && is(ka, all)) return bv;
        if (b == Bin::Or && is(kb, all)) return bv;
        if (b == Bin::Or && is(ka, all)) return a;
        if ((b == Bin::And || b == Bin::Or) && a == bv) return a;
        return std::nullopt;
    }
    case Op::Cmp: {
        const uint8_t p = op.code;
        if (p <= pred::TRUE_) {
            if (op.a.kind != V::Const || op.b.kind != V::Const) return std::nullopt;
            const Const& cx = consts_[op.a.i].second;
            const Const& cy = consts_[op.b.i].second;
            if (cx.kind != Const::Float || cy.kind != Const::Float) return std::nullopt;
            float x, y;
            const uint32_t bx = uint32_t(cx.x), by = uint32_t(cy.x);
            std::memcpy(&x, &bx, 4);
            std::memcpy(&y, &by, 4);
            const bool unordered = std::isnan(x) || std::isnan(y);
            const bool holds = unordered ? (p & 8) != 0
                                         : (((p & 1) && x == y) || ((p & 2) && x > y) || ((p & 4) && x < y));
            return bool_(holds);
        }
        if (p < pred::EQ || p > pred::SLE) return std::nullopt;
        auto holds = [p](uint64_t x, uint64_t y, uint32_t bits) {
            const int64_t sx = as_signed(bits, x), sy = as_signed(bits, y);
            switch (p) {
            case pred::EQ: return x == y;
            case pred::NE: return x != y;
            case pred::IUGT: return x > y;
            case pred::IUGE: return x >= y;
            case pred::IULT: return x < y;
            case pred::IULE: return x <= y;
            case pred::SGT: return sx > sy;
            case pred::SGE: return sx >= sy;
            case pred::SLT: return sx < sy;
            default: return sx <= sy;
            }
        };
        const auto ka = int_k(op.a), kb = int_k(op.b);
        if (ka && kb) return bool_(holds(ka->second, kb->second, ka->first));
        if (op.a == op.b) return bool_(holds(0, 0, 32));
        if (p == pred::NE && kb && kb->second == 0 && op.a.kind == V::Inst) {
            const Op& z = insts_[op.a.i].op;
            if (z.kind == Op::Cast && Cast(z.code) == Cast::ZExt && type_of(z.a) == ty) return z.a;
        }
        return std::nullopt;
    }
    case Op::Select: {
        const V c = op.a;
        V t = op.b, f = op.c;
        if (const auto kc = int_k(c)) return kc->second != 0 ? t : f;
        bool inner = false;
        while (t.kind == V::Inst && insts_[t.i].op.kind == Op::Select && insts_[t.i].op.a == c) {
            t = insts_[t.i].op.b;
            inner = true;
        }
        while (f.kind == V::Inst && insts_[f.i].op.kind == Op::Select && insts_[f.i].op.a == c) {
            f = insts_[f.i].op.c;
            inner = true;
        }
        if (t == f) return t;
        const auto kt = int_k(t), kf = int_k(f);
        if (int_bits(ty) == 1u && kt && kt->second == 1 && kf && kf->second == 0) return c;
        if (inner) {
            insts_[i].op.b = t;
            insts_[i].op.c = f;
            changed = true;
        }
        return std::nullopt;
    }
    case Op::Cast: {
        const V x = op.a;
        const Ty from = type_of(x);
        std::optional<std::pair<Cast, V>> through;
        if (x.kind == V::Inst && insts_[x.i].op.kind == Op::Cast)
            through = std::pair{Cast(insts_[x.i].op.code), insts_[x.i].op.a};
        const Cast c = Cast(op.code);
        if (c == Cast::Bitcast) {
            if (from == ty) return x;
            if (through && through->first == Cast::Bitcast && type_of(through->second) == ty) return through->second;
            if (x.kind != V::Const) return std::nullopt;
            const bool to_float = types_[ty.id].kind == TypeDef::Float;
            const Const kc = consts_[x.i].second;
            if (kc.kind == Const::Int && to_float && int_bits(from) == 32u) return f32(uint32_t(kc.x));
            if (kc.kind == Const::Float && int_bits(ty) == 32u) return int_const(ty, int64_t(int32_t(uint32_t(kc.x))));
            return std::nullopt;
        }
        if (c == Cast::ZExt || c == Cast::SExt || c == Cast::Trunc) {
            const auto to = int_bits(ty);
            if (!to) return std::nullopt;
            if (const auto kx = int_k(x)) {
                const uint64_t v = c == Cast::SExt ? uint64_t(as_signed(kx->first, kx->second)) : kx->second;
                return k(ty, *to, v);
            }
            if (c == Cast::Trunc && through && (through->first == Cast::ZExt || through->first == Cast::SExt) &&
                type_of(through->second) == ty)
                return through->second;
            return std::nullopt;
        }
        return std::nullopt;
    }
    default: return std::nullopt;
    }
}

Effect Module::klass(const std::vector<Effect>& effects, uint32_t i) const {
    const Op& op = insts_[i].op;
    switch (op.kind) {
    case Op::Bin: case Op::Cast: case Op::Cmp: case Op::Select: case Op::Extract: case Op::Gep: return Effect::Pure;
    case Op::Load: {
        V base = op.a;
        if (op.a.kind == V::Inst && insts_[op.a.i].op.kind == Op::Gep) base = insts_[op.a.i].op.a;
        if (base.kind == V::Global && globals_[base.i].init) return Effect::Pure;
        return Effect::Reads;
    }
    case Op::Store: case Op::AtomicRmw: case Op::CmpXchg: return Effect::Writes;
    case Op::Phi: return Effect::Lanes;
    case Op::Call: return effects[op.n];
    }
    return Effect::Writes;
}

bool Module::stores_to_buffers() const {
    for (const Block& blk : blocks_)
        for (uint32_t i : blk.body) {
            const Op& op = insts_[i].op;
            if (op.kind != Op::Call) continue;
            const std::string_view n = stripped(funcs_[op.n].name);
            if (n.starts_with("bufferStore") || n.starts_with("rawBufferStore") || n.starts_with("atomic")) return true;
        }
    return false;
}

bool Module::fixed_read(uint32_t i, bool every) const {
    auto call = [&](V v, std::string_view name) -> const std::vector<V>* {
        if (v.kind != V::Inst) return nullptr;
        const Op& op = insts_[v.i].op;
        if (op.kind != Op::Call || funcs_[op.n].name != name) return nullptr;
        return &op.args;
    };
    const Op& op = insts_[i].op;
    if (op.kind != Op::Call) return false;
    const std::string_view n = stripped(funcs_[op.n].name);
    if (!(n.starts_with("rawBufferLoad") || n.starts_with("bufferLoad"))) return false;
    if (every) return true;
    if (op.args.size() < 2) return false;
    const auto* annotated = call(op.args[1], "dx.op.annotateHandle");
    if (!annotated || annotated->size() < 2) return false;
    const auto* made = call((*annotated)[1], "dx.op.createHandleFromBinding");
    if (!made || made->size() < 2 || (*made)[1].kind != V::Const) return false;
    const Const& bind = consts_[(*made)[1].i].second;
    if (bind.kind != Const::Aggregate) return false;
    auto field = [&](size_t k) -> std::optional<uint64_t> {
        if (k >= bind.of.size()) return std::nullopt;
        const Const& c = consts_[bind.of[k]].second;
        if (c.kind != Const::Int) return std::nullopt;
        return uint64_t(c.x) & 0xffff'ffff;
    };
    const auto f0 = field(0);
    if (!f0) return false;
    const bool table = *f0 == SLOT_TABLES || *f0 == SLOT_SHIFTS || *f0 == SLOT_STRIDES;
    const auto f2 = field(2);
    if (!f2) return false;
    if (!table || *f2 != ROOT_CBV_SPACE) return false;
    const auto f3 = field(3);
    return f3 && *f3 == 0;
}

namespace {

std::optional<Key> key_of(const std::vector<Inst>& insts, const std::vector<TypeDef>& types, uint32_t i) {
    const Inst& inst = insts[i];
    const Op& op = inst.op;
    Key k{uint8_t(op.kind)};
    switch (op.kind) {
    case Op::Bin: {
        const Bin b = Bin(op.code);
        const bool commutes = (b == Bin::Add || b == Bin::Mul || b == Bin::And || b == Bin::Or || b == Bin::Xor) &&
                              types[inst.ty.id].kind == TypeDef::Int;
        k.code = op.code;
        if (commutes && op.b < op.a) {
            k.a = op.b;
            k.b = op.a;
        } else {
            k.a = op.a;
            k.b = op.b;
        }
        return k;
    }
    case Op::Cast: k.code = op.code; k.n = inst.ty.id; k.a = op.a; return k;
    case Op::Cmp: k.code = op.code; k.a = op.a; k.b = op.b; return k;
    case Op::Select: k.a = op.a; k.b = op.b; k.c = op.c; return k;
    case Op::Extract: k.a = op.a; k.n = op.n; return k;
    case Op::Call: k.n = op.n; k.args = op.args; return k;
    case Op::Gep: k.n = op.n; k.a = op.a; k.args = op.args; return k;
    case Op::Load: k.a = op.a; return k;
    default: return std::nullopt;
    }
}

}  // namespace

struct Merger {
    Module& m;

    Tree dominator_tree() const {
        const size_t n = m.blocks_.size();
        auto succs = [&](size_t b) { return successors(m.blocks_[b].term); };
        std::vector<bool> seen(n, false);
        std::vector<size_t> post;
        std::vector<std::pair<size_t, size_t>> stack{{0, 0}};
        seen[0] = true;
        while (!stack.empty()) {
            auto& top = stack.back();
            const size_t b = top.first, k = top.second++;
            const Succs s = succs(b);
            if (k < s.len) {
                if (!seen[s.to[k]]) {
                    seen[s.to[k]] = true;
                    stack.emplace_back(s.to[k], 0);
                }
            } else {
                post.push_back(b);
                stack.pop_back();
            }
        }
        std::reverse(post.begin(), post.end());
        Tree t;
        t.order = std::move(post);
        std::vector<size_t> number(n, SIZE_MAX);
        for (size_t k = 0; k < t.order.size(); ++k) number[t.order[k]] = k;
        t.preds.assign(n, {});
        for (size_t b : t.order)
            for (size_t s : succs(b)) t.preds[s].push_back(b);
        std::vector<size_t> idom(n, SIZE_MAX);
        idom[0] = 0;
        bool changed = true;
        while (changed) {
            changed = false;
            for (size_t k = 1; k < t.order.size(); ++k) {
                const size_t b = t.order[k];
                size_t now = SIZE_MAX;
                for (size_t p : t.preds[b]) {
                    if (idom[p] == SIZE_MAX) continue;
                    if (now == SIZE_MAX) {
                        now = p;
                        continue;
                    }
                    size_t x = p, y = now;
                    while (x != y) {
                        while (number[x] > number[y]) x = idom[x];
                        while (number[y] > number[x]) y = idom[y];
                    }
                    now = x;
                }
                if (idom[b] != now) {
                    idom[b] = now;
                    changed = true;
                }
            }
        }
        t.children.assign(n, {});
        for (size_t k = 1; k < t.order.size(); ++k) t.children[idom[t.order[k]]].push_back(t.order[k]);
        return t;
    }

    void learn(V v, bool holds, Facts& facts, Learned& learned, uint32_t depth) const {
        if (v.kind != V::Inst) return;
        if (facts.bits.contains(v)) return;
        facts.bits.emplace(v, holds);
        learned.bits.push_back(v);
        if (depth == 0) return;
        const Op& op = m.insts_[v.i].op;
        if (op.kind == Op::Bin) {
            const Bin b = Bin(op.code);
            if (b == Bin::And && holds) {
                learn(op.a, true, facts, learned, depth - 1);
                learn(op.b, true, facts, learned, depth - 1);
            } else if (b == Bin::Or && !holds) {
                learn(op.a, false, facts, learned, depth - 1);
                learn(op.b, false, facts, learned, depth - 1);
            } else if (b == Bin::Xor) {
                const auto ka = m.int_k(op.a), kb = m.int_k(op.b);
                V x;
                uint64_t k;
                if (!ka && kb && kb->first == 1) {
                    x = op.a;
                    k = kb->second;
                } else if (ka && ka->first == 1 && !kb) {
                    x = op.b;
                    k = ka->second;
                } else {
                    return;
                }
                learn(x, holds != (k != 0), facts, learned, depth - 1);
            }
        } else if (op.kind == Op::Cmp) {
            const CmpKey key{opposite(op.code), op.a, op.b};
            if (facts.compares.emplace(key, !holds).second) learned.compares.push_back(key);
        }
    }

    bool run(uint32_t passes) {
        if (m.blocks_.empty()) return false;
        const std::vector<Effect> effects = m.effects();
        const Tree tree = dominator_tree();
        std::optional<bool> fixed;
        if (passes & opt::FIXED) fixed = !m.stores_to_buffers();
        std::vector<std::optional<V>> repl(m.insts_.size());
        bool changed = false;
        if (passes & opt::FOLD) {
            bool again = true;
            while (again) {
                again = false;
                for (size_t b : tree.order)
                    for (uint32_t p : m.blocks_[b].phis) {
                        if (repl[p]) continue;
                        const Op& op = m.insts_[p].op;
                        if (op.kind != Op::Phi) continue;
                        std::optional<V> one;
                        bool same = true;
                        for (const auto& [v0, from] : op.incoming) {
                            const V v = resolve(repl, v0);
                            if (v == V::inst(p)) continue;
                            if (!one) one = v;
                            else if (*one != v) same = false;
                        }
                        if (same && one) {
                            repl[p] = *one;
                            again = true;
                            changed = true;
                        }
                    }
            }
        }
        // An index a heap handle takes as alike in every lane is not made one
        // with an index another takes as differing.
        const std::vector<uint8_t> index_kinds = amd_forms() ? m.heap_index_kinds() : std::vector<uint8_t>{};
        const auto kept_apart = [&](V first, uint32_t second) {
            if (index_kinds.empty() || first.kind != V::Inst) return false;
            const uint8_t a = index_kinds[first.i], b = index_kinds[second];
            return a != 0 && b != 0 && a != b;
        };
        std::unordered_map<Key, V, KeyHash> known, read;
        Facts facts;
        const V yes = m.bool_(true), no = m.bool_(false);
        struct Step {
            bool enter;
            size_t b;
            std::vector<Key> keys;
            Learned learned;
        };
        std::vector<Step> steps;
        steps.push_back({true, 0, {}, {}});
        auto known_bit = [&](V v) {
            auto it = facts.bits.find(v);
            if (it == facts.bits.end()) return v;
            return it->second ? yes : no;
        };
        while (!steps.empty()) {
            Step step = std::move(steps.back());
            steps.pop_back();
            if (!step.enter) {
                for (const Key& k : step.keys) known.erase(k);
                for (V v : step.learned.bits) facts.bits.erase(v);
                for (const CmpKey& k : step.learned.compares) facts.compares.erase(k);
                continue;
            }
            const size_t b = step.b;
            std::vector<Key> added;
            Learned learned;
            if ((passes & opt::FACTS) && tree.preds[b].size() == 1) {
                const size_t p = tree.preds[b][0];
                const auto& term = m.blocks_[p].term;
                if (term && term->kind == Term::CondBr && term->t != term->f)
                    learn(resolve(repl, term->cond), b == term->t, facts, learned, 8);
            }
            read.clear();
            if ((passes & opt::REUSE) && m.blocks_[b].phis.size() > 1) {
                std::unordered_map<JoinKey, V, JoinHash> joins;
                for (uint32_t p : m.blocks_[b].phis) {
                    if (repl[p]) continue;
                    const Ty ty = m.insts_[p].ty;
                    const Op& op = m.insts_[p].op;
                    if (op.kind != Op::Phi) continue;
                    JoinKey key;
                    for (const auto& [v, from] : op.incoming) key.emplace_back(from, resolve(repl, v));
                    std::sort(key.begin(), key.end());
                    key.emplace_back(size_t(ty.id), V::global(UINT32_MAX));
                    auto it = joins.find(key);
                    if (it != joins.end()) {
                        repl[p] = it->second;
                        changed = true;
                    } else {
                        joins.emplace(std::move(key), V::inst(p));
                    }
                }
            }
            std::vector<uint32_t> body = std::move(m.blocks_[b].body);
            m.blocks_[b].body.clear();
            std::vector<uint32_t> kept;
            kept.reserve(body.size());
            for (uint32_t i : body) {
                map_operands(m.insts_[i].op, [&](V v) {
                    v = resolve(repl, v);
                    const V bit = known_bit(v);
                    changed |= bit != v;
                    return bit;
                });
                {
                    const Op& op = m.insts_[i].op;
                    if (op.kind == Op::Cmp) {
                        auto it = facts.compares.find({op.code, op.a, op.b});
                        if (it != facts.compares.end()) {
                            repl[i] = it->second ? yes : no;
                            changed = true;
                            continue;
                        }
                    }
                }
                if (passes & opt::FOLD) {
                    if (const auto v = m.simplify(i, changed)) {
                        repl[i] = *v;
                        changed = true;
                        continue;
                    }
                }
                const Effect cls = m.klass(effects, i);
                bool unchanging = false;
                if (cls == Effect::Pure) unchanging = (passes & opt::REUSE) != 0;
                else if (cls == Effect::Reads) unchanging = fixed && m.fixed_read(i, *fixed);
                if (unchanging) {
                    if (auto key = key_of(m.insts_, m.types_, i)) {
                        auto it = known.find(*key);
                        if (it != known.end()) {
                            if (!kept_apart(it->second, i)) {
                                repl[i] = it->second;
                                changed = true;
                                continue;
                            }
                        } else {
                            known.emplace(*key, V::inst(i));
                            added.push_back(std::move(*key));
                        }
                    }
                }
                if ((passes & opt::LOADS) && (cls == Effect::Reads || cls == Effect::Lanes)) {
                    if (auto key = key_of(m.insts_, m.types_, i)) {
                        auto it = read.find(*key);
                        if (it != read.end()) {
                            repl[i] = it->second;
                            changed = true;
                            continue;
                        }
                        read.emplace(std::move(*key), V::inst(i));
                    }
                }
                if (cls == Effect::Writes) read.clear();
                kept.push_back(i);
            }
            m.blocks_[b].body = std::move(kept);
            if (auto& term = m.blocks_[b].term; term && term->kind == Term::CondBr)
                term->cond = known_bit(resolve(repl, term->cond));
            steps.push_back({false, b, std::move(added), std::move(learned)});
            const auto& children = tree.children[b];
            for (auto it = children.rbegin(); it != children.rend(); ++it) steps.push_back({true, *it, {}, {}});
        }
        if (!changed) return false;
        for (Block& blk : m.blocks_) {
            std::erase_if(blk.phis, [&](uint32_t p) { return repl[p].has_value(); });
            if (blk.term && blk.term->kind == Term::CondBr) blk.term->cond = resolve(repl, blk.term->cond);
        }
        for (const Block& blk : m.blocks_) {
            for (uint32_t i : blk.phis) map_operands(m.insts_[i].op, [&](V v) { return resolve(repl, v); });
            for (uint32_t i : blk.body) map_operands(m.insts_[i].op, [&](V v) { return resolve(repl, v); });
        }
        return true;
    }
};

bool Module::merge(uint32_t passes) { return Merger{*this}.run(passes); }

bool Module::prune() {
    bool changed = false;
    for (size_t b = 0; b < blocks_.size(); ++b) {
        const auto term = blocks_[b].term;
        if (!term || term->kind != Term::CondBr || term->t == term->f) continue;
        const auto kc = int_k(term->cond);
        if (!kc) continue;
        const size_t taken = kc->second != 0 ? term->t : term->f;
        const size_t not_taken = kc->second != 0 ? term->f : term->t;
        blocks_[b].term = Term::br(taken);
        changed = true;
        for (uint32_t p : blocks_[not_taken].phis)
            if (insts_[p].op.kind == Op::Phi)
                std::erase_if(insts_[p].op.incoming, [&](const auto& x) { return x.second == b; });
    }
    if (!changed) return false;
    const std::vector<bool> r = reached();
    for (size_t b = 0; b < blocks_.size(); ++b) {
        if (!r[b]) continue;
        for (uint32_t p : blocks_[b].phis)
            if (insts_[p].op.kind == Op::Phi)
                std::erase_if(insts_[p].op.incoming, [&](const auto& x) { return !r[x.second]; });
    }
    return true;
}

bool Module::has_effect(const std::vector<Effect>& effects, uint32_t i) const {
    const Op& op = insts_[i].op;
    switch (op.kind) {
    case Op::Store: case Op::AtomicRmw: case Op::CmpXchg: return true;
    case Op::Call: return effects[op.n] == Effect::Writes;
    default: return false;
    }
}

void Module::drop_dead() {
    const std::vector<Effect> effects = this->effects();
    const std::vector<bool> r = reached();
    std::vector<bool> live(insts_.size(), false);
    std::vector<uint32_t> work;
    auto mark = [&](V v) {
        if (v.kind == V::Inst && !live[v.i]) {
            live[v.i] = true;
            work.push_back(v.i);
        }
    };
    for (size_t b = 0; b < blocks_.size(); ++b) {
        if (!r[b]) continue;
        for (uint32_t i : blocks_[b].body)
            if (has_effect(effects, i)) mark(V::inst(i));
        if (blocks_[b].term && blocks_[b].term->kind == Term::CondBr) mark(blocks_[b].term->cond);
    }
    while (!work.empty()) {
        const uint32_t i = work.back();
        work.pop_back();
        for_each_operand(insts_[i].op, mark);
    }
    for (size_t b = 0; b < blocks_.size(); ++b) {
        Block& blk = blocks_[b];
        if (r[b]) {
            std::erase_if(blk.body, [&](uint32_t i) { return !live[i]; });
            std::erase_if(blk.phis, [&](uint32_t i) { return !live[i]; });
        } else {
            blk.body.clear();
            blk.phis.clear();
        }
    }
    drop_unused_functions();
    drop_unused_tables();
}

Usage Module::usage() const {
    Usage u;
    const std::vector<bool> r = reached();
    auto wide = [&](Ty t) { return types_[t.id].kind == TypeDef::Int && types_[t.id].n == 64; };
    auto annotation = [&](V h) -> std::optional<std::pair<int64_t, int64_t>> {
        if (h.kind != V::Inst) return std::nullopt;
        const Op& op = insts_[h.i].op;
        if (op.kind != Op::Call || funcs_[op.n].name != "dx.op.annotateHandle") return std::nullopt;
        if (op.args.size() < 3 || op.args[2].kind != V::Const) return std::nullopt;
        const Const& props = consts_[op.args[2].i].second;
        if (props.kind != Const::Aggregate) return std::nullopt;
        if (props.of.size() < 2) throw ir::Panic{"a handle annotation without its two fields"};
        const Const& k0 = consts_[props.of[0]].second;
        const Const& k1 = consts_[props.of[1]].second;
        if (k0.kind != Const::Int || k1.kind != Const::Int) return std::nullopt;
        return std::pair{k0.x, k1.x};
    };
    for (size_t b = 0; b < blocks_.size(); ++b) {
        if (!r[b]) continue;
        auto each = [&](uint32_t i) {
            const Inst& inst = insts_[i];
            u.int64 |= wide(inst.ty);
            for_each_operand(inst.op, [&](V v) { u.int64 |= wide(type_of(v)); });
            if (inst.op.kind != Op::Call) return;
            const auto& args = inst.op.args;
            const std::string_view name = stripped(funcs_[inst.op.n].name);
            if (name.starts_with("wave") || name.starts_with("quad")) {
                u.wave_ops = true;
            } else if (name == "createHandleFromHeap") {
                const auto ks = args.size() > 2 ? int_k(args[2]) : std::nullopt;
                if (ks && ks->second == 0) u.heap_views = true;
                else u.heap_samplers = true;
            } else if (name.starts_with("atomic") && name.ends_with(".i64")) {
                u.atomic64 = true;
            } else if (name.starts_with("textureLoad") || name.starts_with("bufferLoad")) {
                const auto a = args.size() > 1 ? annotation(args[1]) : std::nullopt;
                u.typed_uav_loads |= !a || ((a->first & 0x1000) != 0 && (a->second >> 8 & 0xff) > 1);
            }
        };
        for (uint32_t i : blocks_[b].phis) each(i);
        for (uint32_t i : blocks_[b].body) each(i);
    }
    return u;
}

void Module::drop_unused_tables() {
    std::vector<bool> used;
    for (const Global& g : globals_) used.push_back(!g.init.has_value());
    auto all = [&] { return std::all_of(used.begin(), used.end(), [](bool u) { return u; }); };
    if (all()) return;
    for (const Block& blk : blocks_) {
        auto mark = [&](uint32_t i) {
            for_each_operand(insts_[i].op, [&](V v) {
                if (v.kind == V::Global) used[v.i] = true;
            });
        };
        for (uint32_t i : blk.phis) mark(i);
        for (uint32_t i : blk.body) mark(i);
    }
    for (const MdDef& md : mds_)
        if (md.kind == MdDef::Value && md.v.kind == V::Global) used[md.v.i] = true;
    if (all()) return;
    std::vector<uint32_t> now(used.size(), UINT32_MAX);
    uint32_t next = 0;
    for (size_t g = 0; g < used.size(); ++g)
        if (used[g]) now[g] = next++;
    std::vector<Global> kept;
    for (size_t g = 0; g < globals_.size(); ++g)
        if (used[g]) kept.push_back(std::move(globals_[g]));
    globals_ = std::move(kept);
    auto renumber = [&](V v) { return v.kind == V::Global && used[v.i] ? V::global(now[v.i]) : v; };
    for (Inst& inst : insts_) map_operands(inst.op, renumber);
    for (MdDef& md : mds_)
        if (md.kind == MdDef::Value) md.v = renumber(md.v);
}

void Module::drop_unused_functions() {
    std::vector<bool> used;
    for (const Func& f : funcs_) used.push_back(f.body);
    for (const Block& blk : blocks_) {
        for (uint32_t i : blk.phis)
            if (insts_[i].op.kind == Op::Call) used[insts_[i].op.n] = true;
        for (uint32_t i : blk.body)
            if (insts_[i].op.kind == Op::Call) used[insts_[i].op.n] = true;
    }
    for (const MdDef& md : mds_)
        if (md.kind == MdDef::Value && md.v.kind == V::Func) used[md.v.i] = true;
    if (std::all_of(used.begin(), used.end(), [](bool u) { return u; })) return;
    std::vector<uint32_t> now(used.size(), UINT32_MAX);
    uint32_t next = 0;
    for (size_t f = 0; f < used.size(); ++f)
        if (used[f]) now[f] = next++;
    std::vector<Func> kept;
    for (size_t f = 0; f < funcs_.size(); ++f)
        if (used[f]) kept.push_back(std::move(funcs_[f]));
    funcs_ = std::move(kept);
    func_ids_.clear();
    for (size_t f = 0; f < funcs_.size(); ++f) func_ids_.emplace(funcs_[f].name, uint32_t(f));
    // A call of a dropped function is in no block: its number points at
    // nothing (UINT32_MAX) rather than at whichever function now has its old
    // place, for a clean-up run again over the module (hoist.cpp)
    // that looks at every instruction.
    for (Inst& inst : insts_)
        if (inst.op.kind == Op::Call && inst.op.n < used.size())
            inst.op.n = used[inst.op.n] ? now[inst.op.n] : UINT32_MAX;
    for (MdDef& md : mds_)
        if (md.kind == MdDef::Value && md.v.kind == V::Func) md.v.i = now[md.v.i];
}

}  // namespace vicious::shader::emit
