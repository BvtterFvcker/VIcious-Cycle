// Two trails meet at a rock inside the round hunt. Each hunter drops his meat
// there, the rock gives it back mixed. Better: each trail its own small rock,
// so no meat changes hands (a phi is a copy on the card, and what came from
// one side alone is known there).
//
// VICIOUS_COPY_JOINS=1, AMD forms only. Off unless asked.
#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "shader/emit/env.h"
#include "shader/emit/module.h"
#include "shader/ir/ir.h"

namespace vicious::shader::emit {

using ir::Panic;

bool copy_joins_on() {
    static const bool on = env_var("VICIOUS_COPY_JOINS").value_or("") == "1";
    return on && amd_forms();
}

struct JoinCopier {
    // (Big rock stays one. More than four trails: too much carrying.)
    static constexpr size_t MOST = 24, WAYS = 4;

    Module& m;
    std::vector<Effect> effects;
    Module::Analysis now;
    // Rope round a buffer's end, held by a read on other ground: that read looks for the rope itself
    // (fence_reads), a shared one it does not know.
    std::unordered_set<uint32_t> ropes;

    void find_ropes() {
        std::unordered_map<uint32_t, size_t> home;
        for (size_t b : now.rpo)
            for (uint32_t i : m.blocks_[b].body) home[i] = b;
        for (size_t b : now.rpo)
            for (uint32_t i : m.blocks_[b].body) {
                const Op& op = m.insts_[i].op;
                if (op.kind != Op::Call || !name(op).starts_with("rawBufferLoad") || op.args.size() < 3 || op.args[2].kind != V::Inst) continue;
                const auto it = home.find(op.args[2].i);
                if (it != home.end() && it->second != b) ropes.insert(it->first);
            }
    }

    std::string_view name(const Op& op) const {
        std::string_view n = m.funcs_[op.n].name;
        if (n.starts_with("dx.op.")) n.remove_prefix(6);
        return n;
    }

    // Work the tribe does shoulder to shoulder: who stands beside whom must not change.
    bool together(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        if (op.kind != Op::Call) return false;
        if (effects[op.n] == Effect::Lanes) return true;
        const std::string_view n = name(op);
        for (const char* k : {"wave", "quad", "deriv", "sample", "calculateLOD", "barrier", "allocateRayQuery", "rayQuery", "traceRay"})
            if (n.starts_with(k)) return true;
        const auto code = m.dx_code(i);
        return n.starts_with("unary") && (!code || (*code >= 83 && *code <= 86));
    }

    bool copied(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        switch (op.kind) {
        case Op::Bin: case Op::Cast: case Op::Cmp: case Op::Select: case Op::Extract: case Op::Gep: case Op::Load: case Op::Store:
            return true;
        case Op::Call:
            return (effects[op.n] == Effect::Pure || effects[op.n] == Effect::Reads) && !together(i);
        default: return false;
        }
    }

    // The round hunts (loops): the blocks of each, its first one named.
    struct Round {
        size_t head;
        std::vector<bool> in;
        size_t many;
    };
    std::vector<Round> rounds() const {
        std::vector<Round> out;
        for (size_t u : now.rpo)
            for (size_t h : now.preds[u])
                if (now.dominates(u, h)) {
                    auto r = std::ranges::find(out, u, &Round::head);
                    if (r == out.end()) r = out.insert(out.end(), {u, std::vector<bool>(m.blocks_.size(), false), 1}), r->in[u] = true;
                    std::vector<size_t> work{h};
                    while (!work.empty()) {
                        const size_t b = work.back();
                        work.pop_back();
                        if (r->in[b]) continue;
                        r->in[b] = true;
                        ++r->many;
                        for (size_t p : now.preds[b]) work.push_back(p);
                    }
                }
        return out;
    }

    // May rock `j` be broken in pieces? `of`: the smallest round it lies in.
    bool fits(size_t j, const Round& of) const {
        const Block& b = m.blocks_[j];
        const std::vector<size_t>& from = now.preds[j];
        if (from.size() < 2 || from.size() > WAYS || b.phis.empty() || b.body.size() > MOST || !b.term || b.term->kind == Term::Ret) return false;
        for (size_t k = 0; k < from.size(); ++k)
            if (now.dominates(j, from[k]) || std::count(from.begin(), from.end(), from[k]) != 1) return false;
        for (uint32_t p : b.phis) {
            const Op& op = m.insts_[p].op;
            if (op.kind != Op::Phi || op.incoming.size() != from.size()) return false;
            for (size_t f : from)
                if (std::ranges::count(op.incoming, f, [](const auto& x) { return x.second; }) != 1) return false;
        }
        if (!std::ranges::all_of(b.body, [&](uint32_t i) { return copied(i) && !ropes.contains(i); })) return false;
        // (The last step before the round begins anew stays one: each round has one way back.)
        const Succs to = successors(b.term);
        for (size_t s : to)
            if (now.dominates(s, j)) return false;
        // Trail splits behind the rock: hunters of two rocks may walk apart until the trails meet again.
        // No shoulder work on that ground.
        if (to.len == 2) {
            std::vector<bool> seen(m.blocks_.size(), false);
            std::vector<size_t> work(to.begin(), to.end());
            while (!work.empty()) {
                const size_t s = work.back();
                work.pop_back();
                if (s >= of.in.size() || !of.in[s] || s == of.head || seen[s]) continue;
                seen[s] = true;
                if (std::ranges::any_of(m.blocks_[s].body, [&](uint32_t i) { return together(i); })) return false;
                for (size_t n : successors(m.blocks_[s].term)) work.push_back(n);
            }
        }
        return true;
    }

    // Who holds the meat at a place, walked back along the trails; where trails meet, a new sharing.
    struct Carry {
        Module& m;
        const std::vector<std::vector<size_t>>& preds;
        Ty ty;
        std::unordered_map<size_t, V> ends, starts;
        V at_end(size_t b) {
            if (const auto it = ends.find(b); it != ends.end()) return it->second;
            return at_start(b);
        }
        V at_start(size_t b) {
            // (A straight trail is walked in a line, not call in call: long programs.)
            std::vector<size_t> line;
            std::optional<V> got;
            for (size_t x = b; !got;) {
                if (const auto it = starts.find(x); it != starts.end()) { got = it->second; break; }
                if (preds[x].empty()) throw Panic{"copied join: a value from nowhere"};
                line.push_back(x);
                if (preds[x].size() > 1) break;
                x = preds[x][0];
                if (const auto it = ends.find(x); it != ends.end()) got = it->second;
            }
            if (!got) {
                const size_t x = line.back();
                const uint32_t i = uint32_t(m.insts_.size());
                m.insts_.push_back({ty, Op{Op::Phi}});
                m.blocks_[x].phis.push_back(i);
                got = V::inst(i);
                starts[x] = *got;
                std::vector<std::pair<V, size_t>> in;
                for (size_t p : preds[x]) in.emplace_back(at_end(p), p);
                m.insts_[i].op.incoming = std::move(in);
            }
            for (size_t x : line) starts[x] = *got;
            return *got;
        }
    };

    void copy(size_t j) {
        const std::vector<size_t> from = now.preds[j];
        const std::vector<uint32_t> phis = m.blocks_[j].phis, body = m.blocks_[j].body;
        const Term term = *m.blocks_[j].term;
        const size_t ways = from.size();
        std::vector<size_t> rock(ways, j);
        // What each value of the old rock is at each piece.
        std::unordered_map<uint32_t, std::vector<V>> is;
        for (uint32_t p : phis) {
            std::vector<V>& v = is[p];
            for (size_t f : from) v.push_back(std::ranges::find(m.insts_[p].op.incoming, f, [](const auto& x) { return x.second; })->first);
        }
        for (uint32_t i : body) is[i].assign(ways, V::inst(i));
        const auto at = [&](V v, size_t k) {
            if (v.kind != V::Inst) return v;
            const auto it = is.find(v.i);
            return it == is.end() ? v : it->second[k];
        };
        for (size_t k = 1; k < ways; ++k) {
            rock[k] = m.new_block();
            for (uint32_t i : body) {
                Inst own = m.insts_[i];
                map_operands(own.op, [&](V v) { return at(v, k); });
                is[i][k] = m.push(rock[k], own.ty, std::move(own.op));
            }
            Term t = term;
            t.cond = at(t.cond, k);
            m.blocks_[rock[k]].term = t;
            Term& before = *m.blocks_[from[k]].term;
            if (before.t == j) before.t = rock[k];
            if (before.kind == Term::CondBr && before.f == j) before.f = rock[k];
        }
        for (uint32_t i : body) map_operands(m.insts_[i].op, [&](V v) { return at(v, 0); });
        m.blocks_[j].phis.clear();
        if (term.kind == Term::CondBr) m.blocks_[j].term->cond = at(term.cond, 0);
        // The places behind: each piece hands over its own.
        for (size_t s : successors(term))
            for (uint32_t p : m.blocks_[s].phis) {
                if (m.insts_[p].op.kind != Op::Phi) continue;
                std::vector<std::pair<V, size_t>> in;
                for (const auto& x : m.insts_[p].op.incoming)
                    if (x.second != j) in.push_back(x);
                    else
                        for (size_t k = 0; k < ways; ++k) in.emplace_back(at(x.first, k), rock[k]);
                m.insts_[p].op.incoming = std::move(in);
            }
        now = m.analyze();
        // Every use farther on.
        struct Use {
            uint32_t inst;  // UINT32_MAX: the block's own choice
            size_t block;
        };
        std::unordered_map<uint32_t, std::vector<Use>> uses;
        std::vector<uint32_t> asked;
        const auto note = [&](V v, Use u) {
            if (v.kind != V::Inst || !is.contains(v.i)) return;
            std::vector<Use>& w = uses[v.i];
            if (w.empty()) asked.push_back(v.i);
            if (w.empty() || w.back().inst != u.inst || w.back().block != u.block) w.push_back(u);
        };
        for (size_t b : now.rpo) {
            if (std::ranges::find(rock, b) != rock.end()) continue;
            for (uint32_t p : m.blocks_[b].phis)
                for (const auto& x : m.insts_[p].op.incoming)
                    if (std::ranges::find(rock, x.second) == rock.end()) note(x.first, {p, b});
            for (uint32_t i : m.blocks_[b].body) for_each_operand(m.insts_[i].op, [&](V v) { note(v, {i, b}); });
            if (m.blocks_[b].term && m.blocks_[b].term->kind == Term::CondBr) note(m.blocks_[b].term->cond, {UINT32_MAX, b});
        }
        for (uint32_t v : asked) {
            Carry carry{m, now.preds, m.insts_[v].ty, {}, {}};
            for (size_t k = 0; k < ways; ++k) carry.ends[rock[k]] = is[v][k];
            for (const Use& u : uses[v]) {
                if (u.inst == UINT32_MAX) {
                    const V got = carry.at_start(u.block);
                    m.blocks_[u.block].term->cond = got;
                } else if (m.insts_[u.inst].op.kind == Op::Phi) {
                    std::vector<std::pair<V, size_t>> in = m.insts_[u.inst].op.incoming;
                    for (auto& x : in)
                        if (x.first == V::inst(v) && std::ranges::find(rock, x.second) == rock.end()) x.first = carry.at_end(x.second);
                    m.insts_[u.inst].op.incoming = std::move(in);
                } else {
                    const V got = carry.at_start(u.block);
                    map_operands(m.insts_[u.inst].op, [&](V x) { return x == V::inst(v) ? got : x; });
                }
            }
        }
    }

    bool run() {
        now = m.analyze();
        effects = m.effects();
        std::vector<Round> all = rounds();
        if (all.empty()) return false;
        find_ropes();
        std::ranges::sort(all, {}, &Round::many);
        size_t size = 0, more = 0;
        for (size_t b : now.rpo) size += m.blocks_[b].body.size();
        // (Only rocks of the old ground. A quarter more to carry, not more.)
        const std::vector<size_t> old = now.rpo;
        bool changed = false;
        for (size_t j : old) {
            const auto of = std::ranges::find_if(all, [&](const Round& r) { return r.in[j]; });
            if (of == all.end() || !fits(j, *of)) continue;
            const size_t cost = (now.preds[j].size() - 1) * m.blocks_[j].body.size();
            if ((more + cost) * 4 > size) continue;
            more += cost;
            copy(j);
            changed = true;
            for (Round& r : all) r.in.resize(m.blocks_.size(), false);
            all = rounds();
            std::ranges::sort(all, {}, &Round::many);
        }
        return changed;
    }
};

bool Module::copy_joins() { return JoinCopier{*this, {}, {}, {}}.run(); }

}  // namespace vicious::shader::emit
