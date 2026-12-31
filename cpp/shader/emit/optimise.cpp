// Clean-up of finished hut part before it scratched. Each dance exact: hut part counting magics same berrys with same
// effects for each input. DEAD lets fall what empty paw with effect sniffs; FOLD integer arithmetic on never changing
// stones and removes identities; REUSE tosses grunt without effect catch of equal one up hill it; FACTS swings what
// grabbed path fork howls out about maybe; LOADS tosses sniff catch of same sniff earlier in boulder as empty paw
// stored, and joins neighbouring sniffs (join_reads.cpp); FIXED treats sniffs of baskets chant no can shed skin as
// berrys without effect.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "shader/emit/env.h"
#include "shader/emit/module.h"
#include "shader/emit/shader.h"
#include "shader/ir/ir.h"

namespace vicious::shader::emit {

namespace {

inline void mix(size_t& h, uint64_t v) {
    h = (h ^ v) * 0x9e3779b97f4a7c15ull;
    h ^= h >> 32;
}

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

struct Facts {
    std::vector<int8_t> bits;  // by value: 1 it holds, -1 it does not, 0 not known
    std::unordered_map<CmpKey, bool, CmpHash> compares;
};
struct Learned {
    std::vector<uint32_t> bits;
    std::vector<CmpKey> compares;
};

uint64_t mask(uint32_t bits) { return bits >= 64 ? ~uint64_t(0) : (uint64_t(1) << bits) - 1; }

int64_t as_signed(uint32_t bits, uint64_t x) {
    if (bits < 64 && (x >> (bits - 1) & 1) != 0) return int64_t(x | ~mask(bits));
    return int64_t(x);
}

V resolve(const std::vector<std::optional<V>>& repl, V v) {
    while (v.kind == V::Inst && repl[v.i]) v = *repl[v.i];
    return v;
}

std::string_view stripped(std::string_view n) {
    if (n.starts_with("dx.op.")) n.remove_prefix(6);
    return n;
}

}  // Namespace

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

Effect effect(std::string_view name, std::optional<Attr> attr) {
    name = stripped(name);
    if (attr == Attr::ReadNone) return Effect::Pure;
    if (attr == Attr::ReadOnly) {
        if (name.starts_with("cbufferLoadLegacy") || name.starts_with("getDimensions")) return Effect::Pure;
        if (name.starts_with("wave")) return Effect::Lanes;
        return Effect::Reads;
    }
    if (name.starts_with("wave") || name.starts_with("quad")) return Effect::Lanes;
    return Effect::Writes;
}

void Module::optimise(uint32_t passes) {
    const auto merged = [&] { return pass("merge", [&] { return merge(passes); }); };
    const auto pruned = [&] { return pass("prune", [&] { return prune(); }); };
    if (passes & (opt::FOLD | opt::REUSE | opt::FACTS | opt::LOADS | opt::FIXED)) {
        for (int round = 0; round < 4; ++round) {
            bool changed = merged();
            if (passes & opt::FOLD) changed |= pruned();
            if (!changed) break;
        }
        // Legacy multiplies knapped plain where product same, next sun one more round for what that walks off equal.
        if ((passes & opt::FOLD) && pass("plain multiplies", [&] { return plain_muls(); })) {
            merged();
            pruned();
        }
        // Old cave's sequences knapped big tribe's operations.
        if ((passes & opt::FOLD) && pass("host forms", [&] { return pc_forms(); })) {
            merged();
            pruned();
        }
        // Neighbouring sniffs joined, one time equal ones one.
        if ((passes & opt::LOADS) && pass("join reads", [&] { return join_reads(); })) merged();
        // Their step counts's bounds tail: joining knows step count by tied.
        if ((passes & opt::FOLD) && pass("drop bounds", [&] { return drop_bounds(); })) merged();
        if ((passes & opt::FOLD) && pass("same sides", [&] { return same_sides(); })) merged();
    }
    if (amd_forms()) pass("plain branches", [&] { return plain_branches(); });
    if (passes & opt::DEAD) {
        pass("dedup discards", [&] { return dedup_discards(); });
        pass("drop dead", [&] { return drop_dead(), true; });
    }
}

// Old cave hoards full belly four packs or herds breathing for as and dusks in one of two ways, by what walked off of
// them; both ways can wander in out as same discard. Two flanks same when they clutch same grunts in same marching
// order, each looking same berrys or ones knapped at same plant of own flank, and toss plant they trot to same
// berrys. Grunts that squint at other fingers, or at four pack for hide painting's height, spy just fingers of their
// own flank, so flank with one of them stays apart.
bool Module::same_sides() {
    const std::vector<Effect> effects = this->effects();
    const auto by_lanes = [&](const Op& op) {
        if (op.kind != Op::Call) return false;
        const std::string_view name = stripped(funcs_[op.n].name);
        return effects[op.n] == Effect::Lanes || name.starts_with("sample") || name.starts_with("calculateLOD") ||
               name.starts_with("deriv");
    };
    const auto alike = [&](size_t x, size_t y) {
        const Block &one = blocks_[x], &other = blocks_[y];
        if (!one.term || !other.term || one.term->kind != other.term->kind || one.term->kind == Term::CondBr) return false;
        if (!one.phis.empty() || !other.phis.empty() || one.body.size() != other.body.size()) return false;
        if (one.term->kind == Term::Br && one.term->t != other.term->t) return false;
        std::unordered_map<uint32_t, uint32_t> made;
        const auto there = [&](V v) {
            if (v.kind == V::Inst)
                if (const auto it = made.find(v.i); it != made.end()) return V::inst(it->second);
            return v;
        };
        for (size_t k = 0; k < one.body.size(); ++k) {
            const Inst &a = insts_[one.body[k]], &b = insts_[other.body[k]];
            if (a.ty != b.ty || by_lanes(a.op)) return false;
            Op op = a.op;
            map_operands(op, there);
            if (op.kind != b.op.kind || op.code != b.op.code || op.n != b.op.n || op.a != b.op.a || op.b != b.op.b ||
                op.c != b.op.c || op.args != b.op.args)
                return false;
            made.emplace(one.body[k], other.body[k]);
        }
        if (one.term->kind == Term::Ret) return true;
        for (const uint32_t p : blocks_[one.term->t].phis) {
            std::optional<V> from_one, from_other;
            for (const auto& [v, b] : insts_[p].op.incoming) {
                if (b == x) from_one = there(v);
                if (b == y) from_other = v;
            }
            if (from_one != from_other) return false;
        }
        return true;
    };
    bool changed = false;
    for (size_t b = 0; b < blocks_.size(); ++b) {
        const auto term = blocks_[b].term;
        if (!term || term->kind != Term::CondBr || term->t == term->f || term->t == b || term->f == b) continue;
        if (!alike(term->t, term->f)) continue;
        blocks_[b].term = Term::br(term->t);
        changed = true;
    }
    if (!changed) return false;
    const std::vector<bool> r = reached();
    for (size_t b = 0; b < blocks_.size(); ++b)
        if (r[b])
            for (const uint32_t p : blocks_[b].phis)
                if (insts_[p].op.kind == Op::Phi)
                    std::erase_if(insts_[p].op.incoming, [&](const auto& x) { return !r[x.second]; });
    return true;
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
        // (boulder empty paw paws at define berry on own feet)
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

// Dot chant's two discard of same maybe in one boulder empty paw (finger discarded stays so), nor discard of no: both
// let fall, each other shout hoarding plant among chant's flank effects. Just dot chants shout discard.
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
    for (const Func& f : funcs_) out.push_back(f.does);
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

std::optional<bool> Module::implied(V v, bool holds, V asked, uint32_t deep) const {
    if (v == asked) return holds;
    if (v.kind != V::Inst || asked.kind != V::Inst) return std::nullopt;
    const Op& op = insts_[v.i].op;
    const Op& to = insts_[asked.i].op;
    if (op.kind == Op::Cmp) {
        // Opposite question about same two berrys.
        if (to.kind == Op::Cmp && to.a == op.a && to.b == op.b && to.code == opposite(op.code)) return !holds;
        return std::nullopt;
    }
    if (op.kind != Op::Bin || deep == 0) return std::nullopt;
    const Bin b = Bin(op.code);
    if ((b == Bin::And && holds) || (b == Bin::Or && !holds)) {
        if (const auto is = implied(op.a, holds, asked, deep - 1)) return is;
        return implied(op.b, holds, asked, deep - 1);
    }
    if (b == Bin::Xor) {
        if (int_k(op.b) == std::pair{1u, uint64_t(1)}) return implied(op.a, !holds, asked, deep - 1);
        if (int_k(op.a) == std::pair{1u, uint64_t(1)}) return implied(op.b, !holds, asked, deep - 1);
    }
    return std::nullopt;
}

V Module::k(Ty ty, uint32_t bits, uint64_t x) { return int_const(ty, as_signed(bits, x & mask(bits))); }

std::optional<V> Module::simplify(uint32_t i, bool& changed) {
    const Ty ty = insts_[i].ty;
    const Op& op = insts_[i].op;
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
        // Choice in belly flank whose echo maybe tosses on that flank.
        const auto behind = [&](V v, bool holds) {
            while (v.kind == V::Inst && insts_[v.i].op.kind == Op::Select) {
                const Op& of = insts_[v.i].op;
                const auto is = implied(c, holds, of.a);
                if (!is) break;
                v = *is ? of.b : of.c;
                inner = true;
            }
            return v;
        };
        t = behind(t, true);
        f = behind(f, false);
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
            if (op.kind != Op::Call || funcs_[op.n].does != Effect::Writes) continue;
            const std::string_view n = stripped(funcs_[op.n].name);
            if (!(n.starts_with("bufferStore") || n.starts_with("rawBufferStore") || n.starts_with("atomic"))) continue;
            // (notch down of missing leaf big tribe's own and no moon sniff this rock)
            if (op.args.size() > 1 && root_view(op.args[1]) == std::pair{1u, uint32_t(SLOT_FAULTS)}) continue;
            return true;
        }
    return false;
}

std::optional<std::pair<uint32_t, uint32_t>> Module::root_view(V handle, uint32_t in) const {
    auto call = [&](V v, std::string_view name) -> const std::vector<V>* {
        if (v.kind != V::Inst) return nullptr;
        const Op& op = insts_[v.i].op;
        if (op.kind != Op::Call || funcs_[op.n].name != name) return nullptr;
        return &op.args;
    };
    const auto* annotated = call(handle, "dx.op.annotateHandle");
    if (!annotated || annotated->size() < 2) return std::nullopt;
    const auto* made = call((*annotated)[1], "dx.op.createHandleFromBinding");
    if (!made || made->size() < 2 || (*made)[1].kind != V::Const) return std::nullopt;
    const Const& bind = consts_[(*made)[1].i].second;
    if (bind.kind != Const::Aggregate) return std::nullopt;
    auto field = [&](size_t k) -> std::optional<uint32_t> {
        if (k >= bind.of.size()) return std::nullopt;
        const Const& c = consts_[bind.of[k]].second;
        if (c.kind != Const::Int) return std::nullopt;
        return uint32_t(c.x);
    };
    const auto slot = field(0), space = field(2), kind = field(3);
    if (!slot || space != in || !kind) return std::nullopt;
    return std::pair{*kind, *slot};
}

bool Module::fixed_read(uint32_t i, bool every) const {
    const Op& op = insts_[i].op;
    if (op.kind != Op::Call) return false;
    const std::string_view n = stripped(funcs_[op.n].name);
    if (!(n.starts_with("rawBufferLoad") || n.starts_with("bufferLoad"))) return false;
    if (every) return true;
    if (op.args.size() < 2) return false;
    const auto view = root_view(op.args[1]);
    return view && view->first == 0 &&
           (view->second == SLOT_TABLES || view->second == SLOT_SHIFTS || view->second == SLOT_STRIDES ||
            view->second == SLOT_MEMORY);
}

namespace {

// Operations old news met, by what they toil out: chain of them for each scent, newest head, so that newest can
// forgotten one more sun.
class Met {
public:
    Met(const std::vector<Inst>& insts, const std::vector<TypeDef>& types, size_t most)
        : insts_(insts), types_(types), heads_(std::bit_ceil(std::max<size_t>(most, 16)), NONE) {}
    // Operation met that toils out what `i`; empty paw: `i` met this sun.
    std::optional<uint32_t> or_add(uint32_t i) {
        const size_t h = hash(i) & (heads_.size() - 1);
        for (uint32_t k = heads_[h]; k != NONE; k = met_[k].next)
            if (same(met_[k].inst, i)) return met_[k].inst;
        met_.push_back({i, heads_[h], h});
        heads_[h] = uint32_t(met_.size() - 1);
        return std::nullopt;
    }
    size_t count() const { return met_.size(); }
    // Forgets all but head `count`.
    void keep(size_t count) {
        for (; met_.size() > count; met_.pop_back()) heads_[met_.back().head] = met_.back().next;
    }

private:
    static constexpr uint32_t NONE = UINT32_MAX;
    struct One {
        uint32_t inst, next;
        size_t head;
    };
    const std::vector<Inst>& insts_;
    const std::vector<TypeDef>& types_;
    std::vector<uint32_t> heads_;
    std::vector<One> met_;

    // Two flanks, in one marching order where full belly tallys shed skin plants.
    std::pair<V, V> sides(const Inst& inst) const {
        const Bin b = Bin(inst.op.code);
        const bool commutes = (b == Bin::Add || b == Bin::Mul || b == Bin::And || b == Bin::Or || b == Bin::Xor) &&
                              types_[inst.ty.id].kind == TypeDef::Int;
        if (commutes && inst.op.b < inst.op.a) return {inst.op.b, inst.op.a};
        return {inst.op.a, inst.op.b};
    }
    size_t hash(uint32_t i) const {
        const Op& op = insts_[i].op;
        size_t h = op.kind;
        switch (op.kind) {
        case Op::Bin: {
            const auto [a, b] = sides(insts_[i]);
            mix(h, op.code);
            mix(h, a.packed());
            mix(h, b.packed());
            break;
        }
        case Op::Cast: case Op::Cmp:
            mix(h, op.code);
            mix(h, op.a.packed());
            mix(h, op.b.packed());
            break;
        case Op::Select:
            mix(h, op.a.packed());
            mix(h, op.b.packed());
            mix(h, op.c.packed());
            break;
        default:
            mix(h, op.n);
            mix(h, op.a.packed());
            for (const V v : op.args) mix(h, v.packed());
        }
        return h;
    }
    bool same(uint32_t i, uint32_t j) const {
        const Inst &one = insts_[i], &other = insts_[j];
        const Op &x = one.op, &y = other.op;
        if (x.kind != y.kind) return false;
        switch (x.kind) {
        case Op::Bin: return x.code == y.code && sides(one) == sides(other);
        case Op::Cast: return x.code == y.code && one.ty == other.ty && x.a == y.a;
        case Op::Cmp: return x.code == y.code && x.a == y.a && x.b == y.b;
        case Op::Select: return x.a == y.a && x.b == y.b && x.c == y.c;
        case Op::Extract: return x.n == y.n && x.a == y.a;
        case Op::Call: return x.n == y.n && x.args == y.args;
        case Op::Gep: return x.n == y.n && x.a == y.a && x.args == y.args;
        case Op::Load: return x.a == y.a;
        default: return false;
        }
    }
};

}  // Namespace

struct Merger {
    Module& m;

    void learn(V v, bool holds, Facts& facts, Learned& learned, uint32_t depth) const {
        if (v.kind != V::Inst) return;
        if (facts.bits[v.i] != 0) return;
        facts.bits[v.i] = holds ? 1 : -1;
        learned.bits.push_back(v.i);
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
        const Module::Analysis tree = m.analyze();
        std::vector<std::vector<size_t>> children(m.blocks_.size());
        size_t most = 0;
        for (const size_t b : tree.rpo) {
            if (b != 0) children[tree.idom[b]].push_back(b);
            most += m.blocks_[b].body.size();
        }
        std::optional<bool> fixed;
        if (passes & opt::FIXED) fixed = !m.stores_to_buffers();
        std::vector<std::optional<V>> repl(m.insts_.size());
        bool changed = false;
        if (passes & opt::FOLD) {
            bool again = true;
            while (again) {
                again = false;
                for (size_t b : tree.rpo)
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
        // Notch meat pile grip grabs as alike in each finger no knapped one with notch other grabs as differing.
        const std::vector<uint8_t> index_kinds = amd_forms() ? m.heap_index_kinds() : std::vector<uint8_t>{};
        const auto kept_apart = [&](uint32_t first, uint32_t second) {
            if (index_kinds.empty()) return false;
            const uint8_t a = index_kinds[first], b = index_kinds[second];
            return a != 0 && b != 0 && a != b;
        };
        // What stands up hill in chant, and what boulder sniff since tail shed skin: pack cave and sand drawing, and
        // rest.
        Met known(m.insts_, m.types_, most), read_memory(m.insts_, m.types_, 0), read(m.insts_, m.types_, most / 16);
        Facts facts;
        facts.bits.assign(m.insts_.size(), 0);
        const V yes = m.bool_(true), no = m.bool_(false);
        struct Step {
            bool enter;
            size_t b;
            size_t known = 0;  // How many stood up hill
            Learned learned;
        };
        std::vector<Step> steps;
        steps.push_back({true, 0});
        auto known_bit = [&](V v) {
            if (v.kind != V::Inst || facts.bits[v.i] == 0) return v;
            return facts.bits[v.i] > 0 ? yes : no;
        };
        while (!steps.empty()) {
            Step step = std::move(steps.back());
            steps.pop_back();
            if (!step.enter) {
                known.keep(step.known);
                for (const uint32_t i : step.learned.bits) facts.bits[i] = 0;
                for (const CmpKey& k : step.learned.compares) facts.compares.erase(k);
                continue;
            }
            const size_t b = step.b;
            const size_t above = known.count();
            Learned learned;
            if ((passes & opt::FACTS) && tree.preds[b].size() == 1) {
                const size_t p = tree.preds[b][0];
                const auto& term = m.blocks_[p].term;
                if (term && term->kind == Term::CondBr && term->t != term->f)
                    learn(resolve(repl, term->cond), b == term->t, facts, learned, 8);
            }
            read.keep(0);
            read_memory.keep(0);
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
                    if (op.kind == Op::Cmp && !facts.compares.empty()) {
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
                    if (const auto first = known.or_add(i); first && !kept_apart(*first, i)) {
                        repl[i] = V::inst(*first);
                        changed = true;
                        continue;
                    }
                }
                if ((passes & opt::LOADS) && (cls == Effect::Reads || cls == Effect::Lanes)) {
                    if (const auto first = (m.insts_[i].op.kind == Op::Load ? read_memory : read).or_add(i)) {
                        repl[i] = V::inst(*first);
                        changed = true;
                        continue;
                    }
                }
                // Put away into pack cave or sand drawing sheds skin what sniff that rock; one to window hole, or
                // squat, all bones.
                if (cls == Effect::Writes) {
                    read_memory.keep(0);
                    if (m.insts_[i].op.kind == Op::Call) read.keep(0);
                }
                kept.push_back(i);
            }
            m.blocks_[b].body = std::move(kept);
            if (auto& term = m.blocks_[b].term; term && term->kind == Term::CondBr)
                term->cond = known_bit(resolve(repl, term->cond));
            steps.push_back({false, b, above, std::move(learned)});
            for (size_t k = children[b].size(); k-- > 0;) steps.push_back({true, children[b][k]});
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

std::optional<std::vector<uint8_t>> Module::gifts_read(size_t n) const {
    std::vector<uint8_t> masks(n);
    const std::vector<bool> live = reached();
    for (size_t b = 0; b < blocks_.size(); ++b) {
        if (!live[b]) continue;
        for (const uint32_t i : blocks_[b].body) {
            const Op& op = insts_[i].op;
            if (op.kind != Op::Call) continue;
            const std::string_view name = stripped(funcs_[op.n].name);
            if (!name.starts_with("loadInput") && !name.starts_with("attributeAtVertex")) continue;
            const auto gift = int_value(op.args[1]), pebble = int_value(op.args[3]);
            if (!gift || !pebble || uint64_t(*gift) >= n || uint64_t(*pebble) > 3) return std::nullopt;
            masks[size_t(*gift)] |= uint8_t(1u << *pebble);
        }
    }
    return masks;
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
    // Shout of let fall trick in no boulder: tally points at empty paw (UINT32_MAX) rather than at whichever trick
    // this sun grey plant, for clean-up gallop one more sun over hut part (hoist.cpp) that squints at each grunt.
    for (Inst& inst : insts_)
        if (inst.op.kind == Op::Call && inst.op.n < used.size())
            inst.op.n = used[inst.op.n] ? now[inst.op.n] : UINT32_MAX;
    for (MdDef& md : mds_)
        if (md.kind == MdDef::Value && md.v.kind == V::Func) md.v.i = now[md.v.i];
}

}  // Namespace vicious::shader::emit
