// Lane pairs: a module written for waves of 64 lanes, rewritten so every host
// thread of a 32-lane wave carries console lanes n (its first, A) and n + 32
// (its second, B). Uniform values are computed once; varying values and every
// instruction with an effect twice, once per lane. A branch on a varying
// condition must close a region with one way in and one join; the region runs
// twice in a row, once under each lane's condition. Wave operations become the
// 64-lane wave's. Anything else is refused with its reason.
#include <algorithm>
#include <array>
#include <climits>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {

// dx.op codes.
constexpr int64_t BARRIER = 80, THREAD_ID = 93, THREAD_ID_IN_GROUP = 95, FLAT_THREAD_ID = 96,
                  WAVE_IS_FIRST_LANE = 110, WAVE_LANE_INDEX = 111, WAVE_LANE_COUNT = 112, WAVE_ANY = 113,
                  WAVE_ALL = 114, WAVE_ALL_EQUAL = 115, WAVE_BALLOT = 116, WAVE_READ_AT = 117, WAVE_READ_FIRST = 118,
                  WAVE_ACTIVE_OP = 119, WAVE_ACTIVE_BIT = 120, WAVE_PREFIX_OP = 121, QUAD_READ_AT = 122,
                  QUAD_OP = 123, WAVE_ALL_BIT_COUNT = 135, WAVE_PREFIX_BIT_COUNT = 136;

constexpr Why NOT_KNOWN = "lane pairs: a wave or thread operation the pairing does not know";
constexpr Why IN_REGION = "lane pairs: a wave operation inside a per-lane branch";
constexpr Why LEAVES = "lane pairs: a lane leaving the program inside a per-lane branch";
constexpr Why ENTERED = "lane pairs: a per-lane branch entered from elsewhere";
constexpr Why JOINED = "lane pairs: a per-lane branch joining other paths";
constexpr Why LOOPS = "lane pairs: a per-lane loop";
constexpr Why MEMORY = "lane pairs: thread-group memory";
constexpr Why BALLOT_USE = "lane pairs: a ballot read other than by its dwords";
constexpr Why REDUCTION = "lane pairs: a wave reduction the pairing does not combine";
constexpr Why MALFORMED = "lane pairs: the paired module is not well formed";

bool is(std::optional<int64_t> c, std::initializer_list<int64_t> any) {
    return c && std::find(any.begin(), any.end(), *c) != any.end();
}

Op call_op(uint32_t f, std::vector<V> args) {
    Op o{Op::Call};
    o.n = f;
    o.args = std::move(args);
    return o;
}
Op bin_op(Bin b, V x, V y) {
    Op o{Op::Bin, uint8_t(b)};
    o.a = x;
    o.b = y;
    return o;
}

}  // namespace

std::optional<int64_t> Module::dx_code(uint32_t i) const {
    const Op& op = insts_[i].op;
    if (op.kind != Op::Call || !funcs_[op.n].name.starts_with("dx.op.") || op.args.empty()) return std::nullopt;
    return int_value(op.args[0]);
}

uint32_t Module::dx_func(std::string_view name, Attr attr, Ty ret, const std::vector<Ty>& params) {
    const Ty i32t = int_(32);
    std::vector<Ty> all{i32t};
    all.insert(all.end(), params.begin(), params.end());
    const Ty fty = func_ty(ret, std::move(all));
    ptr(fty);
    return function("dx.op." + std::string(name), fty, attr, false).i;
}

V Module::make(std::vector<uint32_t>& out, Ty ty, Op op) {
    const uint32_t i = uint32_t(insts_.size());
    insts_.push_back({ty, std::move(op)});
    out.push_back(i);
    return V::inst(i);
}

bool Module::effect_of(uint32_t i) const {
    const Op& op = insts_[i].op;
    switch (op.kind) {
    case Op::Store: case Op::AtomicRmw: case Op::CmpXchg: return true;
    case Op::Call: return effect(funcs_[op.n]) == Effect::Writes;
    default: return false;
    }
}

Why Module::well_formed() const {
    const Analysis a = analyze();
    std::vector<std::optional<std::pair<size_t, size_t>>> place(insts_.size());
    for (size_t b : a.rpo) {
        const Block& blk = blocks_[b];
        size_t k = 0;
        for (const auto* list : {&blk.phis, &blk.body})
            for (uint32_t i : *list) {
                if (place[i]) return MALFORMED;
                place[i] = std::pair{b, k++};
            }
    }
    auto dominates = [&](size_t x, size_t b) {
        while (true) {
            if (x == b) return true;
            if (b == 0 || a.idom[b] == SIZE_MAX) return false;
            b = a.idom[b];
        }
    };
    auto at_end = [&](V v, size_t b) {
        if (v.kind != V::Inst) return true;
        return place[v.i] && dominates(place[v.i]->first, b);
    };
    for (size_t b : a.rpo) {
        const Block& blk = blocks_[b];
        size_t k = 0;
        for (const auto* list : {&blk.phis, &blk.body})
            for (uint32_t i : *list) {
                const size_t at = k++;
                const Inst& inst = insts_[i];
                if (inst.op.kind == Op::Phi) {
                    if (at >= blk.phis.size()) return MALFORMED;
                    std::vector<size_t> from, want = a.preds[b];
                    for (const auto& x : inst.op.incoming) from.push_back(x.second);
                    std::sort(from.begin(), from.end());
                    std::sort(want.begin(), want.end());
                    want.erase(std::unique(want.begin(), want.end()), want.end());
                    if (from != want) return MALFORMED;
                    for (const auto& [v, q] : inst.op.incoming)
                        if (!at_end(v, q) || type_of(v) != inst.ty) return MALFORMED;
                    continue;
                }
                bool ok = at >= blk.phis.size();
                for_each_operand(inst.op, [&](V v) {
                    if (v.kind != V::Inst) return;
                    const auto& p = place[v.i];
                    if (!p) ok = false;
                    else if (p->first == b) ok = ok && p->second < at;
                    else ok = ok && dominates(p->first, b);
                });
                if (!ok) return MALFORMED;
            }
        if (!blk.term) return MALFORMED;
        if (blk.term->kind == Term::CondBr && !at_end(blk.term->cond, b)) return MALFORMED;
    }
    return nullptr;
}

struct Pairing {
    Module& m;
    std::vector<bool> var;
    std::vector<std::optional<size_t>> head;
    std::unordered_map<size_t, size_t> join;
    std::unordered_set<size_t> joins;
    std::unordered_map<uint32_t, std::array<V, 2>> map;
    std::unordered_map<uint32_t, std::array<V, 2>> ballots;
    std::vector<std::pair<uint32_t, size_t>> later;
    std::array<V, 2> lane, flat;

    V at(V v, size_t which) const {
        if (v.kind != V::Inst) return v;
        auto it = map.find(v.i);
        return it == map.end() ? v : it->second[which];
    }

    Why block(size_t b, std::vector<uint32_t> out) {
        if (!joins.contains(b)) {
            std::vector<uint32_t> phis;
            const std::vector<uint32_t> old = std::move(m.blocks_[b].phis);
            m.blocks_[b].phis.clear();
            for (uint32_t i : old) {
                phis.push_back(i);
                later.emplace_back(i, 0);
                if (var[i]) {
                    const Inst inst = m.insts_[i];
                    const V second = m.make(phis, inst.ty, inst.op);
                    later.emplace_back(second.i, 1);
                    map[i] = {V::inst(i), second};
                }
            }
            m.blocks_[b].phis = std::move(phis);
        }
        const std::vector<uint32_t> body = std::move(m.blocks_[b].body);
        m.blocks_[b].body.clear();
        for (uint32_t i : body)
            if (Why w = inst(i, out)) return w;
        m.blocks_[b].body = std::move(out);
        const auto term = m.blocks_[b].term;
        if (term && term->kind == Term::CondBr) {
            auto it = join.find(b);
            if (it != join.end()) region(b, it->second, term->cond, term->t, term->f);
            else m.blocks_[b].term = Term::cond_br(at(term->cond, 0), term->t, term->f);
        }
        return nullptr;
    }

    void region(size_t h, size_t j, V c, size_t t, size_t f) {
        std::vector<size_t> region;
        for (size_t x = 0; x < head.size(); ++x)
            if (head[x] == h) region.push_back(x);
        auto own = [&](uint32_t i) { return is(m.dx_code(i), {WAVE_LANE_INDEX, FLAT_THREAD_ID}); };
        const size_t first_join = m.new_block();
        std::unordered_map<size_t, size_t> copy;
        for (size_t x : region) copy.emplace(x, m.new_block());
        std::unordered_map<uint32_t, V> local;
        for (size_t x : region) {
            const size_t cx = copy[x];
            const auto phis = m.blocks_[x].phis;
            for (uint32_t i : phis) {
                const Inst inst = m.insts_[i];
                local[i] = m.make(m.blocks_[cx].phis, inst.ty, inst.op);
            }
            const auto body = m.blocks_[x].body;
            for (uint32_t i : body) {
                if (own(i)) continue;
                const Inst inst = m.insts_[i];
                local[i] = m.make(m.blocks_[cx].body, inst.ty, inst.op);
            }
        }
        auto second = [&](V v) {
            if (v.kind != V::Inst) return v;
            auto it = local.find(v.i);
            return it != local.end() ? it->second : at(v, 1);
        };
        auto to_copy = [&](size_t x) {
            auto it = copy.find(x);
            return it != copy.end() ? it->second : x;
        };
        for (size_t x : region) {
            const size_t cx = copy[x];
            std::vector<uint32_t> all = m.blocks_[cx].phis;
            all.insert(all.end(), m.blocks_[cx].body.begin(), m.blocks_[cx].body.end());
            for (uint32_t i : all) {
                Op op = m.insts_[i].op;
                map_operands(op, second);
                if (op.kind == Op::Phi)
                    for (auto& e : op.incoming) e.second = e.second == h ? first_join : to_copy(e.second);
                m.insts_[i].op = std::move(op);
            }
            const auto term = m.blocks_[x].term;
            if (term && term->kind == Term::Br) m.blocks_[cx].term = Term::br(to_copy(term->t));
            else if (term && term->kind == Term::CondBr)
                m.blocks_[cx].term = Term::cond_br(second(term->cond), to_copy(term->t), to_copy(term->f));
            else m.blocks_[cx].term = term;
        }
        auto to_first = [&](size_t x) { return x == j ? first_join : x; };
        for (size_t x : region) {
            std::vector<uint32_t> body;
            for (uint32_t i : m.blocks_[x].body)
                if (!own(i)) body.push_back(i);
            auto first_lane = [&](uint32_t i) {
                Op op = m.insts_[i].op;
                map_operands(op, [&](V v) { return at(v, 0); });
                m.insts_[i].op = std::move(op);
            };
            for (uint32_t i : m.blocks_[x].phis) first_lane(i);
            for (uint32_t i : body) first_lane(i);
            m.blocks_[x].body = std::move(body);
            const auto term = m.blocks_[x].term;
            if (term && term->kind == Term::Br) m.blocks_[x].term = Term::br(to_first(term->t));
            else if (term && term->kind == Term::CondBr)
                m.blocks_[x].term = Term::cond_br(at(term->cond, 0), to_first(term->t), to_first(term->f));
        }
        m.blocks_[h].term = Term::cond_br(at(c, 0), to_first(t), to_first(f));
        m.blocks_[first_join].term = Term::cond_br(at(c, 1), to_copy(t), to_copy(f));
        const auto jphis = m.blocks_[j].phis;
        for (uint32_t i : jphis) {
            const Inst inst = m.insts_[i];
            Op a{Op::Phi}, b{Op::Phi};
            for (const auto& [v, q] : inst.op.incoming) {
                a.incoming.emplace_back(at(v, 0), q);
                b.incoming.emplace_back(second(v), q == h ? first_join : to_copy(q));
            }
            const V first = m.make(m.blocks_[first_join].phis, inst.ty, std::move(a));
            m.insts_[i].op = std::move(b);
            map[i] = {first, V::inst(i)};
        }
    }

    Why inst(uint32_t i, std::vector<uint32_t>& out) {
        const Inst inst = m.insts_[i];
        const auto code = m.dx_code(i);
        if (is(code, {WAVE_LANE_INDEX, FLAT_THREAD_ID})) return nullptr;
        if (inst.op.kind == Op::Extract && inst.op.a.kind == V::Inst) {
            auto it = ballots.find(inst.op.a.i);
            if (it != ballots.end()) {
                Op o{Op::Extract};
                o.a = it->second[inst.op.n];
                o.n = 0;
                m.insts_[i].op = std::move(o);
                out.push_back(i);
                return nullptr;
            }
        }
        if (code && *code >= WAVE_IS_FIRST_LANE && *code <= WAVE_PREFIX_OP && inst.op.kind == Op::Call)
            return wave_op(i, *code, inst.op.n, inst.op.args, inst.ty, out);
        Op a = inst.op, b = inst.op;
        map_operands(a, [&](V v) { return at(v, 0); });
        map_operands(b, [&](V v) { return at(v, 1); });
        bool twice = m.effect_of(i);
        if (!twice) {
            std::vector<V> sa, sb;
            for_each_operand(a, [&](V v) { sa.push_back(v); });
            for_each_operand(b, [&](V v) { sb.push_back(v); });
            twice = sa != sb;
        }
        m.insts_[i].op = std::move(a);
        out.push_back(i);
        if (twice) {
            const V second = m.make(out, inst.ty, std::move(b));
            map[i] = {V::inst(i), second};
        }
        return nullptr;
    }

    Why wave_op(uint32_t i, int64_t code, uint32_t f, const std::vector<V>& args, Ty ty, std::vector<uint32_t>& out) {
        if (args.size() < 2) return NOT_KNOWN;
        const V x = args[1];
        const V xa = at(x, 0), xb = at(x, 1);
        auto with = [&](V v) {
            std::vector<V> all = args;
            all[1] = v;
            return call_op(f, std::move(all));
        };
        switch (code) {
        case WAVE_BALLOT: {
            m.insts_[i].op = with(xa);
            out.push_back(i);
            const V second = xa == xb ? V::inst(i) : m.make(out, ty, with(xb));
            ballots[i] = {V::inst(i), second};
            break;
        }
        case WAVE_ANY:
        case WAVE_ALL: {
            V both = xa;
            if (xa != xb) {
                const Ty i1t = m.int_(1);
                both = m.make(out, i1t, bin_op(code == WAVE_ANY ? Bin::Or : Bin::And, xa, xb));
            }
            m.insts_[i].op = with(both);
            out.push_back(i);
            break;
        }
        case WAVE_READ_FIRST:
            m.insts_[i].op = with(xa);
            out.push_back(i);
            break;
        case WAVE_READ_AT: {
            if (args.size() < 3) return NOT_KNOWN;
            const V lane_v = args[2];
            if (xa == xb) {
                map[i] = {xa, xa};
                return nullptr;
            }
            const Ty i1t = m.int_(1), i32t = m.int_(32);
            const V k31 = m.i32(31), k32 = m.i32(32);
            auto read = [&](V l) {
                const V within = m.make(out, i32t, bin_op(Bin::And, l, k31));
                const V a = m.make(out, ty, call_op(f, {args[0], xa, within}));
                const V b = m.make(out, ty, call_op(f, {args[0], xb, within}));
                Op c{Op::Cmp, pred::IULT};
                c.a = l;
                c.b = k32;
                const V low = m.make(out, i1t, std::move(c));
                Op s{Op::Select};
                s.a = low;
                s.b = a;
                s.c = b;
                return m.make(out, ty, std::move(s));
            };
            const V la = at(lane_v, 0), lb = at(lane_v, 1);
            const V a = read(la);
            const V b = la == lb ? a : read(lb);
            map[i] = {a, b};
            break;
        }
        case WAVE_ACTIVE_OP:
        case WAVE_ACTIVE_BIT: {
            m.insts_[i].op = with(xa);
            out.push_back(i);
            const V a = V::inst(i);
            const V b = xa == xb ? a : m.make(out, ty, with(xb));
            const auto op = args.size() > 2 ? m.int_value(args[2]) : std::nullopt;
            if (!op) return REDUCTION;
            V both;
            if (code == WAVE_ACTIVE_OP && *op == 0) {
                both = m.make(out, ty, bin_op(Bin::Add, a, b));
            } else if (code == WAVE_ACTIVE_OP && (*op == 2 || *op == 3)) {
                const bool fl = m.types_[ty.id].kind == TypeDef::Float;
                const bool uns = args.size() > 3 && m.int_value(args[3]) == int64_t(1);
                const bool max = *op == 3;
                const uint32_t binary = fl ? (max ? 35 : 36) : uns ? (max ? 39 : 40) : (max ? 37 : 38);
                const uint32_t g = m.dx_func(fl ? "binary.f32" : "binary.i32", Attr::ReadNone, ty, {ty, ty});
                const V kb = m.i32(binary);
                both = m.make(out, ty, call_op(g, {kb, a, b}));
            } else if (code == WAVE_ACTIVE_BIT && *op >= 0 && *op <= 2) {
                const Bin bb = *op == 0 ? Bin::And : *op == 1 ? Bin::Or : Bin::Xor;
                both = m.make(out, ty, bin_op(bb, a, b));
            } else {
                return REDUCTION;
            }
            map[i] = {both, both};
            break;
        }
        case WAVE_PREFIX_OP: {
            m.insts_[i].op = with(xa);
            out.push_back(i);
            const TypeDef& td = m.types_[ty.id];
            const char* sfx = td.kind == TypeDef::Int && td.n == 32 ? "i32"
                              : td.kind == TypeDef::Float            ? "f32"
                              : td.kind == TypeDef::Double           ? "f64"
                                                                     : nullptr;
            if (!sfx) return REDUCTION;
            const Ty i8t = m.int_(8);
            const uint32_t g = m.dx_func(std::string("waveActiveOp.") + sfx, Attr::NoUnwind, ty, {ty, i8t, i8t});
            const V k = m.i32(uint32_t(WAVE_ACTIVE_OP)), sum = m.i8(0);
            if (args.size() < 4) return NOT_KNOWN;
            const V sign = args[3];
            const V total = m.make(out, ty, call_op(g, {k, xa, sum, sign}));
            const V below = m.make(out, ty, with(xb));
            const V second = m.make(out, ty, bin_op(Bin::Add, total, below));
            map[i] = {V::inst(i), second};
            break;
        }
        default: return NOT_KNOWN;
        }
        return nullptr;
    }
};

Why Module::pair_lanes(std::optional<std::pair<V, std::pair<uint32_t, uint32_t>>> counter) {
    const std::optional<V> own = counter ? std::optional(counter->first) : std::nullopt;
    for (size_t g = 0; g < globals_.size(); ++g)
        if (!globals_[g].init && own != V::global(uint32_t(g))) return MEMORY;
    const Analysis an = analyze();
    const auto& rpo = an.rpo;
    const auto& preds = an.preds;
    const size_t n = blocks_.size(), count = insts_.size();
    std::vector<std::vector<size_t>> back(n + 1);
    for (size_t b : rpo) {
        const Succs s = successors(blocks_[b].term);
        if (s.len == 0) back[n].push_back(b);
        for (size_t t : s) back[t].push_back(b);
    }
    const std::vector<size_t> ipdom = idoms(back, n);

    std::vector<bool> var(count, false);
    std::vector<std::optional<size_t>> head(n);
    std::unordered_map<size_t, size_t> join;
    while (true) {
        bool changed = false;
        while (true) {
            bool more = false;
            std::unordered_set<size_t> joins;
            for (const auto& [h, j] : join) joins.insert(j);
            for (size_t b : rpo) {
                const bool regional = head[b].has_value();
                const bool joined = joins.contains(b);
                const Block& blk = blocks_[b];
                size_t k = 0;
                for (const auto* list : {&blk.phis, &blk.body})
                    for (uint32_t i : *list) {
                        const size_t at = k++;
                        if (var[i]) continue;
                        auto is_var = [&](V v) { return v.kind == V::Inst && var[v.i]; };
                        const Inst& inst = insts_[i];
                        bool v = regional || (joined && at < blk.phis.size());
                        if (!v) {
                            const auto code = dx_code(i);
                            if (is(code, {WAVE_LANE_INDEX, FLAT_THREAD_ID, WAVE_PREFIX_OP})) {
                                v = true;
                            } else if (is(code, {WAVE_ANY, WAVE_ALL, WAVE_BALLOT, WAVE_READ_FIRST, WAVE_ACTIVE_OP,
                                                 WAVE_ACTIVE_BIT})) {
                                v = false;
                            } else if (is(code, {WAVE_READ_AT}) && inst.op.kind == Op::Call) {
                                v = inst.op.args.size() > 2 && is_var(inst.op.args[2]);
                            } else {
                                bool any = effect_of(i);
                                for_each_operand(inst.op, [&](V x) { any = any || is_var(x); });
                                v = any;
                            }
                        }
                        if (v) {
                            var[i] = true;
                            more = true;
                        }
                    }
            }
            changed |= more;
            if (!more) break;
        }
        const auto was = join;
        std::fill(head.begin(), head.end(), std::nullopt);
        join.clear();
        for (size_t h : rpo) {
            if (head[h]) continue;
            const auto& term = blocks_[h].term;
            if (!term || term->kind != Term::CondBr) continue;
            const V c = term->cond;
            const size_t t = term->t, f = term->f;
            if (t == f || !(c.kind == V::Inst && var[c.i])) continue;
            const size_t j = ipdom[h];
            if (j >= n) return LEAVES;
            std::vector<size_t> region;
            std::vector<size_t> stack{t, f};
            while (!stack.empty()) {
                const size_t x = stack.back();
                stack.pop_back();
                if (x == j || head[x] == h) continue;
                if (x == h) return LOOPS;
                if (head[x]) return ENTERED;
                head[x] = h;
                region.push_back(x);
                for (size_t s : successors(blocks_[x].term)) stack.push_back(s);
            }
            auto inside = [&](size_t p) { return p == h || head[p] == h; };
            for (size_t x : region)
                if (!std::all_of(preds[x].begin(), preds[x].end(), inside)) return ENTERED;
            if (!std::all_of(preds[j].begin(), preds[j].end(), inside)) return JOINED;
            join[h] = j;
        }
        if (!changed && was == join) break;
    }

    std::unordered_set<uint32_t> ballot_set;
    for (size_t b : rpo) {
        const Block& blk = blocks_[b];
        for (const auto* list : {&blk.phis, &blk.body})
            for (uint32_t i : *list) {
                const Inst& inst = insts_[i];
                if (inst.op.kind == Op::Store || inst.op.kind == Op::AtomicRmw || inst.op.kind == Op::CmpXchg)
                    return MEMORY;
                const auto code = dx_code(i);
                if (!code) continue;
                const int64_t c = *code;
                if (inst.op.kind == Op::Call && effect(funcs_[inst.op.n]) == Effect::Lanes &&
                    !(c == WAVE_LANE_INDEX || c == WAVE_ANY || c == WAVE_ALL || (c >= WAVE_BALLOT && c <= WAVE_PREFIX_OP)))
                    return NOT_KNOWN;
                switch (c) {
                case BARRIER: return MEMORY;
                case THREAD_ID: case THREAD_ID_IN_GROUP: case WAVE_IS_FIRST_LANE: case WAVE_LANE_COUNT:
                case WAVE_ALL_EQUAL: case QUAD_READ_AT: case QUAD_OP: case WAVE_ALL_BIT_COUNT:
                case WAVE_PREFIX_BIT_COUNT:
                    return NOT_KNOWN;
                default: break;
                }
                const bool wave = c == WAVE_ANY || c == WAVE_ALL || c == WAVE_BALLOT || c == WAVE_READ_AT ||
                                  c == WAVE_READ_FIRST || c == WAVE_ACTIVE_OP || c == WAVE_ACTIVE_BIT ||
                                  c == WAVE_PREFIX_OP;
                if (wave && head[b]) return IN_REGION;
                if (c == WAVE_BALLOT) {
                    ballot_set.insert(i);
                } else if (c == WAVE_ACTIVE_OP || c == WAVE_PREFIX_OP) {
                    const auto op = inst.op.args.size() > 2 ? int_value(inst.op.args[2]) : std::nullopt;
                    const TypeDef& td = types_[inst.ty.id];
                    const bool plain = (td.kind == TypeDef::Int && td.n == 32) || td.kind == TypeDef::Float ||
                                       td.kind == TypeDef::Double;
                    const bool dbl = td.kind == TypeDef::Double;
                    bool ok = false;
                    if (op == int64_t(0)) ok = plain;
                    else if (c == WAVE_ACTIVE_OP && (op == int64_t(2) || op == int64_t(3))) ok = plain && !dbl;
                    if (!ok) return REDUCTION;
                } else if (c == WAVE_ACTIVE_BIT) {
                    const auto op = inst.op.args.size() > 2 ? int_value(inst.op.args[2]) : std::nullopt;
                    if (!op || *op < 0 || *op > 2) return REDUCTION;
                }
            }
    }
    for (size_t b : rpo) {
        const Block& blk = blocks_[b];
        for (const auto* list : {&blk.phis, &blk.body})
            for (uint32_t i : *list) {
                const Op& op = insts_[i].op;
                bool bad = false;
                for_each_operand(op, [&](V v) {
                    bad |= v.kind == V::Inst && ballot_set.contains(v.i) && !(op.kind == Op::Extract && op.n <= 1);
                });
                if (bad) return BALLOT_USE;
            }
    }

    const Ty i32t = int_(32);
    std::vector<uint32_t> pro;
    V lane_a;
    {
        const uint32_t f = dx_func("waveGetLaneIndex", Attr::ReadOnly, i32t, {});
        const V code = i32(uint32_t(WAVE_LANE_INDEX));
        lane_a = make(pro, i32t, call_op(f, {code}));
    }
    const V k32 = i32(32);
    const V lane_b = make(pro, i32t, bin_op(Bin::Add, lane_a, k32));
    V base;
    if (!counter) {
        base = i32(0);
    } else {
        const V lds = counter->first;
        const uint32_t slot_n = counter->second.first, mode_n = counter->second.second;
        const TypeDef pd = types_[type_of(lds).id];
        if (pd.kind != TypeDef::Ptr) return MEMORY;
        const Ty arr = pd.of;
        const uint32_t space = pd.n;
        const TypeDef ad = types_[arr.id];
        if (ad.kind != TypeDef::Array) return MEMORY;
        const Ty pty = ptr_in(ad.of, space);
        const V zero = i32(0), slot = i32(slot_n);
        const Ty vd = void_();
        auto gep = [&] {
            Op o{Op::Gep};
            o.n = arr.id;
            o.a = lds;
            o.args = {zero, slot};
            return make(pro, pty, std::move(o));
        };
        V p = gep();
        {
            Op o{Op::Store};
            o.a = p;
            o.b = zero;
            make(pro, vd, std::move(o));
        }
        const uint32_t f = dx_func("barrier", Attr::NoDuplicate, vd, {i32t});
        const V code = i32(uint32_t(BARRIER)), mode = i32(mode_n);
        make(pro, vd, call_op(f, {code, mode}));
        V first;
        {
            const Ty i1t = int_(1);
            Op o{Op::Cmp, pred::EQ};
            o.a = lane_a;
            o.b = zero;
            first = make(pro, i1t, std::move(o));
        }
        const V k64 = i32(64);
        V add;
        {
            Op o{Op::Select};
            o.a = first;
            o.b = k64;
            o.c = zero;
            add = make(pro, i32t, std::move(o));
        }
        p = gep();
        V old;
        {
            Op o{Op::AtomicRmw, uint8_t(Rmw::Add)};
            o.a = p;
            o.b = add;
            old = make(pro, i32t, std::move(o));
        }
        const uint32_t rf = dx_func("waveReadLaneFirst.i32", Attr::NoUnwind, i32t, {i32t});
        const V rcode = i32(uint32_t(WAVE_READ_FIRST));
        base = make(pro, i32t, call_op(rf, {rcode, old}));
    }
    const V flat_a = make(pro, i32t, bin_op(Bin::Add, base, lane_a));
    const V flat_b = make(pro, i32t, bin_op(Bin::Add, flat_a, k32));

    Pairing p{*this, std::move(var), std::move(head), std::move(join)};
    for (const auto& [h, j] : p.join) p.joins.insert(j);
    p.lane = {lane_a, lane_b};
    p.flat = {flat_a, flat_b};
    for (size_t b : rpo)
        for (uint32_t i : blocks_[b].body) {
            const auto code = dx_code(i);
            if (code == WAVE_LANE_INDEX) p.map[i] = p.lane;
            else if (code == FLAT_THREAD_ID) p.map[i] = p.flat;
        }
    for (size_t b : rpo) {
        if (p.head[b]) continue;
        std::vector<uint32_t> out;
        if (b == 0) out = std::move(pro);
        if (Why w = p.block(b, std::move(out))) return w;
    }
    const auto later = std::move(p.later);
    for (const auto& [i, which] : later) {
        Op op = insts_[i].op;
        map_operands(op, [&](V v) { return p.at(v, which); });
        insts_[i].op = std::move(op);
    }
    return well_formed();
}

}  // namespace vicious::shader::emit
