// A mesh program's output stores placed where their values are made
// (Module::mesh_early).
//
// The console's compiler exports a vertex' place and parameters at the end of
// the program, and the lowering stores each where its export stands: the 26 to
// 53 words of a vertex then hold registers from where they are made to the end.
// NVIDIA's compiler moves no output store up. AMD's cards hold a lane at an
// export, so theirs stay.
//
// The count call goes first, to the end of the block that splits the lanes with
// a vertex from those without (the gate: thread < N, N the same in the whole
// group). A program sets its count to one vertex where it has no triangle to
// draw; the count called for is then N all the same, as lanes below N have
// stored by then. The triangle of such a group names vertex 0 three times.
//
// A slot (one component of an output, at the thread's own vertex) with one
// store has its value followed back, through operations of one value and through
// joins, to the few values it can be; a store of each goes right behind it, or
// later where only that is right. Exact, because
// - each lane stores to its own vertex, inside the gate, below the count, and
//   nothing reads an output;
// - no store is placed in a loop;
// - holds() walks the program forward and finds that on every way a lane inside
//   the gate takes to the old store, the last store placed gave the slot the
//   value the old one gives. Where it finds that not to be so, the slot stays.
//
// A group of several small meshlets, each lane reading its own's N, keeps its
// stores at the end: early ones need a test each there, which costs the card
// more than the registers do.
#include <algorithm>
#include <bit>
#include <deque>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {

constexpr size_t LEAVES = 8, CHAIN = 8, DEEP = 6, NODES = 60;
constexpr int64_t COUNTS = 168, STORE = 171, THREAD = 96, FIRST = 118;

}  // namespace

struct MeshEarly {
    struct Place {
        size_t block = 0, at = 0;
        auto operator<=>(const Place&) const = default;
    };
    // Where the lanes below N part from the others.
    struct Gate {
        size_t block, inside, outside;
    };
    // A value on the way back from the stored one.
    struct Node {
        V v;
        // The node this one was reached from through `ops` (nearest to that node first).
        std::optional<size_t> up;
        std::vector<uint32_t> ops;
        std::optional<size_t> join;                     // the join it is a way into
        size_t from = 0;                                // the block that way (or the old store) is in
        std::optional<size_t> joins;                    // the block whose join this value is
        std::vector<std::pair<size_t, size_t>> ways;    // of that join: from which block, which node
        bool leaf = true, undef = false;
    };

    Module& m;
    uint32_t threads, most;
    Module::Analysis tree;
    std::vector<bool> looped;
    std::unordered_map<uint32_t, Place> made;           // where each instruction stands (a join: at 0)
    std::unordered_set<uint32_t> joins;
    std::vector<Gate> gates;

    std::optional<int64_t> code(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        if (op.kind != Op::Call || op.args.empty()) return std::nullopt;
        return m.int_value(op.args[0]);
    }

    void look() {
        tree = m.analyze();
        made.clear();
        joins.clear();
        for (const size_t b : tree.rpo) {
            for (const uint32_t i : m.blocks_[b].phis) made[i] = {b, 0}, joins.insert(i);
            for (size_t k = 0; k < m.blocks_[b].body.size(); ++k) made[m.blocks_[b].body[k]] = {b, k};
        }
        looped.assign(m.blocks_.size(), false);
        for (const size_t b : tree.rpo) {
            std::vector<bool> seen(m.blocks_.size(), false);
            std::vector<size_t> work{b};
            while (!work.empty() && !looped[b]) {
                const size_t x = work.back();
                work.pop_back();
                for (const size_t s : successors(m.blocks_[x].term)) {
                    if (s == b) looped[b] = true;
                    if (!seen[s]) seen[s] = true, work.push_back(s);
                }
            }
        }
    }

    // What `v` is in thread `t`, worked out from the thread's number alone in
    // no more than `steps`.
    std::optional<uint32_t> in_thread(V v, uint32_t t, uint32_t& steps) const {
        if (const auto k = m.int_k(v)) return uint32_t(k->second);
        if (v.kind != V::Inst || steps == 0) return std::nullopt;
        --steps;
        const Inst& inst = m.insts_[v.i];
        const Op& op = inst.op;
        const auto of = [&](V x) { return in_thread(x, t, steps); };
        if (op.kind == Op::Call) {
            const auto c = code(v.i);
            if (c == THREAD) return t;
            if (c == 52 && op.args.size() == 4) {   // a run of bits: how many, from which, of what
                const auto n = of(op.args[1]), from = of(op.args[2]), x = of(op.args[3]);
                if (!n || !from || !x) return std::nullopt;
                const uint32_t wide = *n & 31, at = *from & 31;
                return wide == 0 ? 0 : *x >> at & (UINT32_MAX >> (32 - wide));
            }
            if (c == 31 && op.args.size() == 2 && m.int_bits(m.type_of(op.args[1])) == 32u) {   // how many bits are set
                const auto x = of(op.args[1]);
                return x ? std::optional(uint32_t(std::popcount(*x))) : std::nullopt;
            }
            return std::nullopt;
        }
        if (op.kind == Op::Cast && (Cast(op.code) == Cast::ZExt || Cast(op.code) == Cast::Trunc)) {
            const auto x = of(op.a);
            const auto wide = m.int_bits(inst.ty);
            if (!x || !wide || *wide > 32) return std::nullopt;
            return *wide == 32 ? *x : *x & ((1u << *wide) - 1);
        }
        if (op.kind == Op::Select) {
            const auto c = of(op.a);
            return c ? of(*c & 1 ? op.b : op.c) : std::nullopt;
        }
        if (op.kind != Op::Bin && op.kind != Op::Cmp) return std::nullopt;
        const auto wide = m.int_bits(m.type_of(op.a));
        if (!wide || *wide > 32) return std::nullopt;
        const auto a = of(op.a);
        const auto b = a ? of(op.b) : std::nullopt;
        if (!b) return std::nullopt;
        if (op.kind == Op::Cmp) {
            switch (op.code) {
            case pred::EQ: return *a == *b;
            case pred::NE: return *a != *b;
            case pred::IULT: return *a < *b;
            case pred::IUGE: return *a >= *b;
            case pred::IUGT: return *a > *b;
            case pred::IULE: return *a <= *b;
            default: return std::nullopt;
            }
        }
        if (*wide != 32 && *wide != 1) return std::nullopt;
        uint32_t r;
        switch (Bin(op.code)) {
        case Bin::Add: r = *a + *b; break;
        case Bin::Sub: r = *a - *b; break;
        case Bin::Mul: r = *a * *b; break;
        case Bin::And: r = *a & *b; break;
        case Bin::Or: r = *a | *b; break;
        case Bin::Xor: r = *a ^ *b; break;
        case Bin::Shl: if (*b > 31) return std::nullopt; r = *a << *b; break;
        case Bin::LShr: if (*b > 31) return std::nullopt; r = *a >> *b; break;
        default: return std::nullopt;
        }
        return *wide == 1 ? r & 1 : r;
    }
    bool the_thread(V v) const {
        if (v.kind != V::Inst) return false;
        for (uint32_t t = 0; t < threads; ++t)
            if (uint32_t steps = 200; in_thread(v, t, steps) != t) return false;
        return true;
    }
    // The console counts the lanes below its own to know its thread's number,
    // wave by wave. Each value that comes to that number in every thread is
    // made the number itself; how many were not.
    size_t number() {
        std::optional<V> self;
        std::unordered_map<uint32_t, V> now;
        for (const uint32_t i : m.blocks_[0].body)
            if (code(i) == THREAD) {
                self = V::inst(i);
                break;
            }
        if (!self) return 0;
        for (const size_t b : tree.rpo)
            for (const uint32_t i : m.blocks_[b].body)
                if (i != self->i && m.int_bits(m.insts_[i].ty) == 32u && the_thread(V::inst(i))) now.emplace(i, *self);
        if (now.empty()) return 0;
        const auto of = [&](V v) {
            const auto it = v.kind == V::Inst ? now.find(v.i) : now.end();
            return it == now.end() ? v : it->second;
        };
        for (Inst& inst : m.insts_) map_operands(inst.op, of);
        for (Block& b : m.blocks_)
            if (b.term && b.term->kind == Term::CondBr) b.term->cond = of(b.term->cond);
        // (first in its block: every use comes after it)
        auto& body = m.blocks_[0].body;
        std::erase(body, self->i);
        body.insert(body.begin(), self->i);
        return now.size();
    }

    // Whether every lane of the group that comes to block `b` came from the block
    // on every way to it (its nearest) by one and the same way.
    bool one_way(size_t b, std::unordered_map<uint32_t, bool>& known) const {
        const size_t top = tree.idom[b];
        if (b == 0 || top == SIZE_MAX || looped[b] || looped[top]) return false;
        std::unordered_set<size_t> met{b};
        std::vector<size_t> work{b};
        while (!work.empty()) {
            const size_t x = work.back();
            work.pop_back();
            for (const size_t p : tree.preds[x]) {
                if (!met.insert(p).second) continue;
                const auto& term = m.blocks_[p].term;
                if (!term || (term->kind == Term::CondBr && !alike(term->cond, known))) return false;
                if (p != top) work.push_back(p);
            }
        }
        return true;
    }

    // Whether `v` is one value in the whole group: made of constants, the
    // group's number and what is read by such values.
    bool alike(V v, std::unordered_map<uint32_t, bool>& known) const {
        if (v.kind != V::Inst) return true;
        if (const auto it = known.find(v.i); it != known.end()) return it->second;
        known[v.i] = false;
        const Op& op = m.insts_[v.i].op;
        bool ok = false;
        switch (op.kind) {
        case Op::Bin: case Op::Cast: case Op::Cmp: case Op::Select: case Op::Extract: ok = true; break;
        case Op::Call: {
            const Func& f = m.funcs_[op.n];
            const auto c = code(v.i);
            const bool thread = c == THREAD || c == 93 || c == 95 || c == 111;
            ok = c == FIRST || (!thread && (f.attr == Attr::ReadNone || (f.attr == Attr::ReadOnly && f.does != Effect::Lanes)));
            break;
        }
        case Op::Phi: ok = made.contains(v.i) && one_way(made.at(v.i).block, known); break;
        default: break;
        }
        if (ok) for_each_operand(op, [&](V x) { ok = ok && alike(x, known); });
        return known[v.i] = ok;
    }

    // The test of block `b`'s branch, where it is "this thread is below N".
    std::optional<std::pair<V, Gate>> gate(size_t b) const {
        const auto& term = m.blocks_[b].term;
        if (!term || term->kind != Term::CondBr || term->t == term->f || term->cond.kind != V::Inst || looped[b]) return std::nullopt;
        const Op& op = m.insts_[term->cond.i].op;
        if (op.kind != Op::Cmp) return std::nullopt;
        V lane, n;
        bool below;
        switch (op.code) {
        case pred::IULT: lane = op.a, n = op.b, below = true; break;
        case pred::IUGT: lane = op.b, n = op.a, below = true; break;
        case pred::IUGE: lane = op.a, n = op.b, below = false; break;
        case pred::IULE: lane = op.b, n = op.a, below = false; break;
        default: return std::nullopt;
        }
        if (!the_thread(lane)) return std::nullopt;
        const size_t in = below ? term->t : term->f, out = below ? term->f : term->t;
        if (tree.preds[in].size() != 1) return std::nullopt;
        return std::pair{n, Gate{b, in, out}};
    }
    // Whether every way to block `b` passes a gate.
    bool after_gate(size_t b) const {
        return std::any_of(gates.begin(), gates.end(), [&](const Gate& g) { return g.block != b && tree.dominates(g.block, b); });
    }
    bool inside(size_t b) const {
        return std::any_of(gates.begin(), gates.end(), [&](const Gate& g) { return tree.dominates(g.inside, b); });
    }

    // Whether the vertex count called for is N, one, or the most there may be:
    // no lane from N on has a vertex.
    bool from_n(V v, V n, int deep = 12) const {
        if (v == n) return true;
        if (v.kind != V::Inst || deep == 0) return false;
        const Op& op = m.insts_[v.i].op;
        if (code(v.i) == FIRST) return from_n(op.args[1], n, deep - 1);
        if (op.kind != Op::Select) return false;
        const auto k = [&](V x) { return m.int_k(x); };
        const auto few = [&](V x) { return k(x) && k(x)->second <= 1; };
        if (few(op.b)) return from_n(op.c, n, deep - 1);
        if (few(op.c)) return from_n(op.b, n, deep - 1);
        // (the least of it and a constant)
        if (op.a.kind != V::Inst || !k(op.c)) return false;
        const Op& test = m.insts_[op.a.i].op;
        return test.kind == Op::Cmp && test.code == pred::IULT && test.a == op.b && test.b == op.c && from_n(op.b, n, deep - 1);
    }

    // The count call at the end of block `to`, with what it needs.
    bool counts_to(uint32_t call, size_t to, V n) {
        const size_t from = made.at(call).block;
        if (from == to || looped[from] || looped[to] || !tree.dominates(to, from)) return false;
        std::vector<uint32_t> bring;
        std::unordered_set<uint32_t> met;
        const std::vector<Effect> effects = m.effects();
        const auto need = [&](auto&& self, V v) -> bool {
            if (v.kind != V::Inst) return true;
            const auto it = made.find(v.i);
            if (it == made.end()) return false;
            if (tree.dominates(it->second.block, to)) return true;
            if (met.contains(v.i)) return true;
            if (joins.contains(v.i) || looped[it->second.block]) return false;
            const Op& op = m.insts_[v.i].op;
            const bool may = op.kind == Op::Bin || op.kind == Op::Cast || op.kind == Op::Cmp || op.kind == Op::Select ||
                             op.kind == Op::Extract ||
                             (op.kind == Op::Call && (effects[op.n] == Effect::Pure || code(v.i) == FIRST));
            if (!may) return false;
            bool ok = true;
            for_each_operand(op, [&](V x) { ok = ok && self(self, x); });
            met.insert(v.i);
            bring.push_back(v.i);
            return ok;
        };
        Op& op = m.insts_[call].op;
        if (op.args.size() != 3 || !from_n(op.args[1], n) || !need(need, op.args[1]) || !need(need, op.args[2]) || !need(need, n))
            return false;
        std::unordered_set<uint32_t> gone(bring.begin(), bring.end());
        gone.insert(call);
        for (Block& b : m.blocks_) std::erase_if(b.body, [&](uint32_t i) { return gone.contains(i); });
        auto& body = m.blocks_[to].body;
        body.insert(body.end(), bring.begin(), bring.end());
        const auto two = [&](uint8_t which, V a, V b) {
            Op cmp;
            cmp.kind = Op::Cmp, cmp.code = which, cmp.a = a, cmp.b = b;
            const V c = m.make(body, m.int_(1), cmp);
            Op pick;
            pick.kind = Op::Select, pick.a = c, pick.b = a, pick.c = b;
            return m.make(body, m.int_(32), pick);
        };
        const V now = two(pred::IUGT, m.insts_[call].op.args[1], two(pred::IULT, n, m.i32(most)));
        m.insts_[call].op.args[1] = now;
        body.push_back(call);
        return true;
    }

    // The one value `i` is made of, where it is made of one and constants alone.
    std::optional<V> made_of_one(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        if (op.kind == Op::Call) {
            const auto c = code(i);
            if (m.funcs_[op.n].attr != Attr::ReadNone || !c || !((*c >= 6 && *c <= 56) || (*c >= 124 && *c <= 131)))
                return std::nullopt;
        } else if (op.kind != Op::Bin && op.kind != Op::Cast && op.kind != Op::Cmp && op.kind != Op::Select) {
            return std::nullopt;
        }
        std::optional<V> one;
        bool more = false;
        for_each_operand(op, [&](V v) {
            if (v.kind != V::Inst) return;
            more |= one && *one != v;
            one = v;
        });
        return more ? std::nullopt : one;
    }
    bool is_undef(V v) const { return v.kind == V::Const && m.consts_[v.i].second.kind == Const::Undef; }

    std::vector<Node> ways_back(V v, size_t store) const {
        std::vector<Node> nodes(1);
        nodes[0].v = v;
        nodes[0].from = store;
        nodes[0].undef = is_undef(v);
        size_t leaves = 1;
        std::deque<std::pair<size_t, size_t>> work{{0, 0}};
        while (!work.empty()) {
            const auto [n, deep] = work.front();
            work.pop_front();
            if (deep == DEEP) continue;
            // back to a join, through operations of one value
            std::vector<uint32_t> ops;
            V x = nodes[n].v;
            bool found = false;
            while (x.kind == V::Inst && !found) {
                if (joins.contains(x.i)) {
                    // (one from before the gate is a value like any other)
                    const size_t at = made.at(x.i).block;
                    found = !looped[at] && after_gate(at);
                    break;
                }
                const auto one = made_of_one(x.i);
                if (!one || ops.size() == CHAIN) break;
                ops.push_back(x.i);
                x = *one;
            }
            if (!found) continue;
            const size_t b = made.at(x.i).block;
            std::vector<V> values;
            std::vector<std::pair<size_t, size_t>> ways;
            for (const auto& [value, from] : m.insts_[x.i].op.incoming) {
                if (std::find(tree.preds[b].begin(), tree.preds[b].end(), from) == tree.preds[b].end()) continue;
                values.push_back(value);
                ways.emplace_back(from, values.size() - 1);
            }
            if (values.empty() || leaves - 1 + values.size() > LEAVES || nodes.size() + 1 + values.size() > NODES) continue;
            size_t join = n;
            if (!ops.empty()) {
                Node behind;
                behind.v = x;
                behind.up = n;
                behind.ops = ops;
                behind.leaf = false;
                nodes.push_back(behind);
                join = nodes.size() - 1;
            }
            nodes[n].leaf = false;
            const size_t base = nodes.size();
            for (size_t k = 0; k < values.size(); ++k) {
                Node way;
                way.v = values[k];
                way.join = join;
                way.from = ways[k].first;
                // (behind an operation undefined is not any value)
                way.undef = is_undef(values[k]) && ops.empty();
                for (size_t up = join; way.undef && (nodes[up].join || nodes[up].up);) {
                    if (nodes[up].up) way.undef = false;
                    else up = *nodes[up].join;
                }
                nodes.push_back(way);
                work.emplace_back(base + k, deep + 1);
                ways[k].second = base + k;
            }
            nodes[join].joins = b;
            nodes[join].ways = std::move(ways);
            leaves += values.size() - 1;
        }
        return nodes;
    }

    // Whether the slot has the stored value at the old store, on every way a
    // lane inside the gate takes there, with the stores placed.
    bool holds(const std::vector<Node>& nodes, const std::vector<std::pair<size_t, Place>>& placed, Place store) const {
        constexpr uint64_t ANY = UINT64_MAX;
        const auto with = [&](size_t node) {
            uint64_t held = 0;
            for (size_t k = 0; k < nodes.size(); ++k)
                if (nodes[k].v == nodes[node].v) held |= uint64_t(1) << k;
            for (size_t n = node; nodes[n].up; held |= uint64_t(1) << n) n = *nodes[n].up;
            return held;
        };
        const auto run = [&](size_t b, uint64_t held, size_t end) {
            std::vector<std::pair<size_t, size_t>> here;
            for (const auto& [leaf, p] : placed)
                if (p.block == b && p.at <= end) here.emplace_back(p.at, leaf);
            std::stable_sort(here.begin(), here.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
            for (const auto& h : here) held = with(h.second);
            return held;
        };
        const auto outside = [&](size_t from, size_t to) {
            return std::any_of(gates.begin(), gates.end(), [&](const Gate& g) { return g.block == from && g.outside == to; });
        };
        std::vector<uint64_t> into(m.blocks_.size(), ANY);
        into[0] = 0;
        for (bool changed = true; changed;) {
            changed = false;
            for (const size_t b : tree.rpo) {
                if (b == 0) continue;
                uint64_t held = ANY;
                for (const size_t p : tree.preds[b]) {
                    if (into[p] == ANY || outside(p, b)) continue;
                    uint64_t on = run(p, into[p], SIZE_MAX);
                    // (inner joins first: they were made last)
                    for (size_t n = nodes.size(); n-- > 0;) {
                        if (nodes[n].joins != b) continue;
                        bool came = false, all = true;
                        for (const auto& [from, way] : nodes[n].ways)
                            if (from == p) came = true, all = all && (nodes[way].undef || (on >> way & 1) != 0);
                        if (came && all) on |= with(n);
                    }
                    held &= on;
                }
                if (held != into[b]) into[b] = held, changed = true;
            }
        }
        return into[store.block] != ANY && (run(store.block, into[store.block], store.at) & 1) != 0;
    }

    // The first and the last place a store of `node`'s value may stand.
    std::optional<std::pair<Place, Place>> places(const Node& node, Place store) const {
        const bool made_here = node.v.kind == V::Inst;
        const Place def = made_here ? made.at(node.v.i) : Place{};
        const size_t first = made_here ? (joins.contains(node.v.i) ? 0 : def.at + 1) : 0;
        std::optional<Place> soon, late;
        for (size_t b = node.from;; b = tree.idom[b]) {
            if (!looped[b] && inside(b)) {
                if (!late) late = Place{b, b == store.block && !node.join ? store.at : m.blocks_[b].body.size()};
                soon = Place{b, made_here && b == def.block ? first : 0};
            }
            if ((made_here && b == def.block) || b == 0) break;
        }
        // (a value from before the gate, stored behind it: right inside)
        if (!late && made_here)
            for (const Gate& g : gates)
                if (!looped[g.inside] && tree.dominates(def.block, g.block)) {
                    soon = late = Place{g.inside, 0};
                    break;
                }
        if (!late) return std::nullopt;
        return std::pair{made_here ? *soon : *late, *late};
    }

    size_t run() {
        std::optional<uint32_t> call;
        for (const Block& b : m.blocks_)
            for (const uint32_t i : b.body)
                if (code(i) == COUNTS) {
                    if (call) return 0;
                    call = i;
                }
        look();
        const size_t numbers = number();
        if (!call || threads > most || m.stores_to_buffers() || !made.contains(*call)) return numbers;
        if (numbers != 0) look();
        // The gate: the first one the count call can go to, and the others of the same N.
        std::vector<std::pair<V, Gate>> found;
        for (const size_t b : tree.rpo)
            if (const auto g = gate(b)) found.push_back(*g);
        std::optional<V> n;
        std::unordered_map<uint32_t, bool> known;
        for (const auto& [count, g] : found)
            if (alike(count, known) && counts_to(*call, g.block, count)) {
                n = count;
                break;
            }
        if (!n) return numbers;
        look();
        for (const auto& [count, g] : found)
            if (count == *n && tree.dominates(made.at(*call).block, g.block)) gates.push_back(g);

        struct Slot {
            V id, row, col;
            std::vector<uint32_t> stores;
        };
        std::vector<Slot> slots;
        for (const size_t b : tree.rpo)
            for (const uint32_t i : m.blocks_[b].body) {
                if (code(i) != STORE) continue;
                const auto& args = m.insts_[i].op.args;
                const auto it = std::find_if(slots.begin(), slots.end(), [&](const Slot& s) {
                    return s.id == args[1] && s.row == args[2] && s.col == args[3];
                });
                if (it != slots.end()) it->stores.push_back(i);
                else slots.push_back({args[1], args[2], args[3], {i}});
            }
        std::unordered_set<uint32_t> gone;
        std::vector<std::pair<Place, std::vector<uint32_t>>> put;
        size_t moved = 0;
        for (const Slot& slot : slots) {
            const uint32_t old = slot.stores[0];
            const Place store = made.at(old);
            const auto args = m.insts_[old].op.args;
            if (args.size() != 6 || !the_thread(args[5]) || looped[store.block]) continue;
            if (std::any_of(slot.stores.begin(), slot.stores.end(), [&](uint32_t i) {
                    return made.at(i).block != store.block || m.insts_[i].op.args != args;
                }))
                continue;
            const std::vector<Node> nodes = ways_back(args[4], store.block);
            std::vector<std::pair<size_t, Place>> placed;
            std::vector<Place> soon;
            for (size_t k = 0; k < nodes.size(); ++k) {
                if (!nodes[k].leaf || nodes[k].undef) continue;
                if (const auto p = places(nodes[k], store)) placed.emplace_back(k, p->second), soon.push_back(p->first);
            }
            if (placed.empty() || !holds(nodes, placed, store)) continue;
            for (size_t k = 0; k < placed.size(); ++k) {
                const Place late = std::exchange(placed[k].second, soon[k]);
                if (!holds(nodes, placed, store)) placed[k].second = late;
            }
            for (const auto& [leaf, place] : placed) {
                std::vector<uint32_t> out;
                V v = nodes[leaf].v;
                for (size_t at = leaf;;) {
                    if (nodes[at].up) {
                        for (size_t k = nodes[at].ops.size(); k-- > 0;) {
                            Op op = m.insts_[nodes[at].ops[k]].op;
                            map_operands(op, [&](V x) { return x.kind == V::Inst ? v : x; });
                            v = m.make(out, m.insts_[nodes[at].ops[k]].ty, op);
                        }
                        at = *nodes[at].up;
                    } else if (nodes[at].join) {
                        at = *nodes[at].join;
                    } else {
                        break;
                    }
                }
                Op op = m.insts_[old].op;
                op.args[4] = v;
                m.make(out, m.insts_[old].ty, op);
                put.emplace_back(place, std::move(out));
            }
            gone.insert(slot.stores.begin(), slot.stores.end());
            ++moved;
        }
        std::stable_sort(put.begin(), put.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        size_t next = 0;
        for (size_t b = 0; b < m.blocks_.size(); ++b) {
            const auto body = std::move(m.blocks_[b].body);
            std::vector<uint32_t> out;
            for (size_t k = 0; k <= body.size(); ++k) {
                for (; next < put.size() && put[next].first == Place{b, k}; ++next)
                    out.insert(out.end(), put[next].second.begin(), put[next].second.end());
                if (k < body.size() && !gone.contains(body[k])) out.push_back(body[k]);
            }
            m.blocks_[b].body = std::move(out);
        }
        return numbers + moved;
    }
};

size_t Module::mesh_early(uint32_t threads, uint32_t vertices) { return MeshEarly{*this, threads, vertices, {}, {}, {}, {}, {}}.run(); }

}  // namespace vicious::shader::emit
