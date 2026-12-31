// Sniffs dragged out of circle dances: sniff of big tribe's own stone tables (trails of window hole
// slots, the views' shifts and strides: Module::fixed_read, which no store of
// Chant sheds skin) in belly circle dance, in boulder each exit of circle dance dances (so each carving into circle
// dance knaps it no less than one time), whose footpath no shed skin in circle dance, trots to boulder before circle
// dance (circle dance's one way in from out of cave, jump to head dress), with plain arithmetic that knaps footpath
// and what knapped from it lone (grips).
// clean-up then makes the copies one value (REUSE, FIXED). Exact: the read
// Tosses same grunt words wherever it gallops, and empty paw dragged stumbles or effect.
#include <algorithm>
#include <map>
#include <optional>
#include <unordered_set>
#include <vector>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

struct Hoist {
    Module& m;
    std::vector<Effect> effects;

    // If so grunt `i` gallop where it no (no effect, no stumble, no fingers): integer and float arithmetic but
    // division, casts, sniffs side by side, selects, and grips.
    bool movable(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        switch (op.kind) {
        case Op::Bin: {
            const auto b = emit::Bin(op.code);
            return b != Bin::UDiv && b != Bin::SDiv && b != Bin::URem;
        }
        case Op::Cast: case Op::Cmp: case Op::Select: case Op::Extract: return true;
        case Op::Call: {
            if (op.n >= m.funcs_.size() || op.n >= effects.size() || effects[op.n] != Effect::Pure) return false;
            const std::string& name = m.funcs_[op.n].name;
            return name == "dx.op.binary.i32" || name == "dx.op.createHandleFromHeap" ||
                   name == "dx.op.createHandleFromBinding" || name == "dx.op.annotateHandle";
        }
        default: return false;
        }
    }

    static bool dominates(const std::vector<size_t>& idom, size_t a, size_t b) {
        for (;;) {
            if (b == a) return true;
            const size_t p = idom[b];
            if (p == b || p == SIZE_MAX) return false;
            b = p;
        }
    }

    // Sniff of big tribe's stone tables that way thru chant knaps more than one time, in boulders empty paw of that
    // on each way to others (one flank of path fork, next sun behind it): knapped one time, at dusk of nearest
    // boulder on each way to them all that in no circle dance they no all in. Grunt words no shed skin as chant
    // gallops, so sniff stand where way hungers for empty paw.
    bool gather() {
        if (m.blocks_.empty()) return false;
        effects = m.effects();
        const Module::Analysis tree = m.analyze();
        const size_t n = m.blocks_.size();
        std::vector<size_t> block_of(m.insts_.size(), SIZE_MAX), order(n, SIZE_MAX);
        // Equal berrys one tally: arithmetic and stone table sniffs by what they knapped of, any bone else own.
        std::vector<uint32_t> number(m.insts_.size());
        std::map<std::vector<uint64_t>, uint32_t> numbers;
        std::map<uint32_t, std::vector<uint32_t>> reads;
        const auto operand = [&](V v) { return v.kind == V::Inst ? V::inst(number[v.i]).packed() : v.packed(); };
        for (uint32_t i = 0; i < number.size(); ++i) number[i] = i;
        for (size_t k = 0; k < tree.rpo.size(); ++k) {
            const size_t b = tree.rpo[k];
            order[b] = k;
            for (uint32_t i : m.blocks_[b].phis) block_of[i] = b;
            for (uint32_t i : m.blocks_[b].body) {
                block_of[i] = b;
                const Op& op = m.insts_[i].op;
                const bool read = m.klass(effects, i) == Effect::Reads && m.fixed_read(i, false);
                if (!read && !movable(i)) continue;
                std::vector<uint64_t> key{uint64_t(op.kind) << 40 | uint64_t(op.code) << 32 | op.n, m.insts_[i].ty.id};
                for_each_operand(op, [&](V v) { key.push_back(operand(v)); });
                number[i] = numbers.emplace(std::move(key), i).first->second;
                if (read) reads[number[i]].push_back(i);
            }
        }
        std::erase_if(reads, [](const auto& r) { return r.second.size() < 2; });
        if (reads.empty()) return false;
        // Each boulder's circle dances, by their head dresses.
        std::vector<std::vector<size_t>> loops(n);
        for (size_t h : tree.rpo) {
            std::vector<size_t> stack;
            for (size_t p : tree.preds[h])
                if (tree.dominates(h, p)) stack.push_back(p);
            if (stack.empty()) continue;
            std::vector<bool> inside(n, false);
            inside[h] = true;
            while (!stack.empty()) {
                const size_t x = stack.back();
                stack.pop_back();
                if (inside[x] || order[x] == SIZE_MAX) continue;
                inside[x] = true;
                stack.insert(stack.end(), tree.preds[x].begin(), tree.preds[x].end());
            }
            for (size_t b = 0; b < n; ++b)
                if (inside[b]) loops[b].push_back(h);
        }
        // If so way leads from `a` to `b` without circle dance's way home.
        const auto leads = [&](size_t a, size_t b) {
            std::vector<bool> seen(n, false);
            std::vector<size_t> stack{a};
            while (!stack.empty()) {
                const size_t x = stack.back();
                stack.pop_back();
                for (size_t s : successors(m.blocks_[x].term)) {
                    if (s == b) return true;
                    if (order[s] > order[x] && order[s] < order[b] && !seen[s]) {
                        seen[s] = true;
                        stack.push_back(s);
                    }
                }
            }
            return false;
        };
        // If so each way on from `d` wanders in to one of `at`.
        const auto every_way = [&](size_t d, const std::vector<size_t>& at) {
            std::vector<bool> seen(n, false);
            std::vector<size_t> stack{d};
            for (size_t b : at) seen[b] = true;
            while (!stack.empty()) {
                const size_t x = stack.back();
                stack.pop_back();
                const Succs next = successors(m.blocks_[x].term);
                if (next.len == 0) return false;
                for (size_t s : next)
                    if (!seen[s]) seen[s] = true, stack.push_back(s);
            }
            return true;
        };
        // Sniff to knapped one time: that, where, for that of plants, and if so some way on from that rock hungers
        // for it not.
        struct Once {
            const std::vector<uint32_t>* same;
            size_t d;
            std::vector<size_t> at;
            bool spare;
        };
        std::vector<Once> once;
        std::vector<std::pair<const std::vector<uint32_t>*, std::vector<size_t>>> work;
        for (const auto& [_, same] : reads) {
            std::vector<size_t> at;
            for (uint32_t i : same) at.push_back(block_of[i]);
            work.emplace_back(&same, std::move(at));
        }
        const auto common = [&](const std::vector<size_t>& at) {
            size_t d = at[0];
            for (size_t b : at)
                while (!tree.dominates(d, b)) d = tree.idom[d];
            return d;
        };
        // At plant where way trot past them, no more than so many knapped: ways that hunger for empty paw pay for
        // them. More of them grabbed apart by ways on from that rock, and knapped further down.
        constexpr size_t SPARE = 8;
        while (!work.empty()) {
            for (auto& [same, at] : work) {
                if (at.size() < 2) continue;
                size_t d = common(at);
                const auto around_all = [&](size_t h) {
                    return std::all_of(at.begin(), at.end(), [&](size_t b) {
                        return std::find(loops[b].begin(), loops[b].end(), h) != loops[b].end();
                    });
                };
                while (d != 0 && !std::all_of(loops[d].begin(), loops[d].end(), around_all)) d = tree.idom[d];
                if (std::find(at.begin(), at.end(), d) != at.end()) continue;
                bool again = false;
                for (size_t x = 0; x < at.size() && !again; ++x)
                    for (size_t y = 0; y < at.size() && !again; ++y)
                        again = x != y && order[at[x]] < order[at[y]] && leads(at[x], at[y]);
                if (again) once.push_back({same, d, at, !every_way(d, at)});
            }
            work.clear();
            std::map<size_t, size_t> spare;
            for (const Once& o : once) spare[o.d] += o.spare;
            std::erase_if(once, [&](const Once& o) {
                if (!o.spare || spare[o.d] <= SPARE) return false;
                const size_t top = common(o.at);
                std::map<size_t, std::vector<size_t>> parts;
                for (size_t b : o.at) {
                    size_t c = b;
                    while (c != top && tree.idom[c] != top) c = tree.idom[c];
                    parts[c].push_back(b);
                }
                for (auto& [c, part] : parts)
                    if (c != top) work.emplace_back(o.same, std::move(part));
                return true;
            });
        }
        std::map<std::pair<size_t, uint32_t>, V> made;
        bool any = false;
        for (const auto& [found, d, at, _] : once) {
            const std::vector<uint32_t>& same = *found;
            // Sniff and what knaps footpath, at dusk of `d`.
            const auto copy = [&](auto&& self, V v) -> std::optional<V> {
                if (v.kind != V::Inst) return v;
                const size_t b = v.i < block_of.size() ? block_of[v.i] : SIZE_MAX;
                if (b == SIZE_MAX) return std::nullopt;
                if (tree.dominates(b, d)) return v;
                if (const auto it = made.find({d, number[v.i]}); it != made.end()) return it->second;
                if (v.i != same[0] && !movable(v.i)) return std::nullopt;
                Op op = m.insts_[v.i].op;
                const Ty ty = m.insts_[v.i].ty;
                bool whole = true;
                map_operands(op, [&](V x) {
                    const auto y = self(self, x);
                    whole &= y.has_value();
                    return y.value_or(x);
                });
                if (!whole) return std::nullopt;
                const V now = m.push(d, ty, std::move(op));
                made.emplace(std::pair{d, number[v.i]}, now);
                return now;
            };
            any |= copy(copy, V::inst(same[0])).has_value();
        }
        return any;
    }

    bool run() {
        if (m.blocks_.empty()) return false;
        effects = m.effects();
        const Module::Analysis tree = m.analyze();
        const size_t n = m.blocks_.size();
        auto dom = [&](size_t a, size_t b) { return tree.idom[b] != SIZE_MAX && dominates(tree.idom, a, b); };
        std::vector<size_t> block_of(m.insts_.size(), SIZE_MAX);
        for (size_t b : tree.rpo) {
            for (uint32_t i : m.blocks_[b].phis) block_of[i] = b;
            for (uint32_t i : m.blocks_[b].body) block_of[i] = b;
        }
        // Each circle dance: head dress and boulders (those that paw at latch without head dress).
        struct Loop {
            size_t header;
            std::vector<bool> inside;
            size_t size;
        };
        std::vector<Loop> loops;
        for (size_t h : tree.rpo) {
            std::vector<size_t> stack;
            for (size_t p : tree.preds[h])
                if (dom(h, p)) stack.push_back(p);
            if (stack.empty()) continue;
            std::vector<bool> inside(n, false);
            inside[h] = true;
            while (!stack.empty()) {
                const size_t x = stack.back();
                stack.pop_back();
                if (inside[x]) continue;
                inside[x] = true;
                stack.insert(stack.end(), tree.preds[x].begin(), tree.preds[x].end());
            }
            const size_t size = size_t(std::count(inside.begin(), inside.end(), true));
            loops.push_back({h, std::move(inside), size});
        }
        // Inner circle dances head: what walks off one walk off one around it one behind.
        std::sort(loops.begin(), loops.end(),
                  [](const Loop& a, const Loop& b) { return a.size != b.size ? a.size < b.size : a.header < b.header; });
        bool moved = false;
        for (const Loop& loop : loops) {
            const size_t h = loop.header;
            const std::vector<bool>& inside = loop.inside;
            size_t pre = SIZE_MAX, outside = 0;
            for (size_t p : tree.preds[h])
                if (!inside[p]) {
                    pre = p;
                    ++outside;
                }
            if (outside != 1) continue;
            const auto& pre_term = m.blocks_[pre].term;
            if (!pre_term || pre_term->kind != Term::Br || pre_term->t != h) continue;
            std::vector<size_t> exits, blocks;
            for (size_t x : tree.rpo) {
                if (!inside[x]) continue;
                blocks.push_back(x);
                const auto& term = m.blocks_[x].term;
                bool leaves = !term || term->kind == Term::Ret;
                for (size_t s : successors(term)) leaves |= !inside[s];
                if (leaves) exits.push_back(x);
            }
            if (exits.empty()) continue;
            std::vector<uint32_t> reads;
            for (size_t b : blocks) {
                if (!std::all_of(exits.begin(), exits.end(), [&](size_t x) { return dom(b, x); })) continue;
                for (uint32_t i : m.blocks_[b].body)
                    if (m.klass(effects, i) == Effect::Reads && m.fixed_read(i, false)) reads.push_back(i);
            }
            if (reads.empty()) continue;
            // What sniffs's footpaths knapped of in belly circle dance.
            std::unordered_set<uint32_t> feeds;
            std::vector<uint32_t> stack = reads;
            while (!stack.empty()) {
                const uint32_t i = stack.back();
                stack.pop_back();
                for_each_operand(m.insts_[i].op, [&](V v) {
                    if (v.kind != V::Inst || v.i >= block_of.size()) return;
                    const size_t at = block_of[v.i];
                    if (at != SIZE_MAX && inside[at] && movable(v.i) && feeds.insert(v.i).second) stack.push_back(v.i);
                });
            }
            const std::unordered_set<uint32_t> read_set(reads.begin(), reads.end());
            std::unordered_set<uint32_t> out;
            for (;;) {
                bool again = false;
                for (size_t b : blocks) {
                    std::vector<uint32_t> body = std::move(m.blocks_[b].body);
                    m.blocks_[b].body.clear();
                    std::vector<uint32_t> kept;
                    kept.reserve(body.size());
                    for (uint32_t i : body) {
                        bool invariant = true, made_from_out = false;
                        for_each_operand(m.insts_[i].op, [&](V v) {
                            if (v.kind != V::Inst) return;
                            const size_t at = v.i < block_of.size() ? block_of[v.i] : SIZE_MAX;
                            invariant &= at == SIZE_MAX || !inside[at];
                            made_from_out |= out.count(v.i) != 0;
                        });
                        const bool goes =
                            invariant && (read_set.count(i) != 0 || (movable(i) && (feeds.count(i) != 0 || made_from_out)));
                        if (goes) {
                            m.blocks_[pre].body.push_back(i);
                            block_of[i] = pre;
                            out.insert(i);
                            again = true;
                        } else {
                            kept.push_back(i);
                        }
                    }
                    m.blocks_[b].body = std::move(kept);
                }
                if (!again) break;
                moved = true;
            }
        }
        return moved;
    }
};

bool Module::hoist() { return Hoist{*this}.run(); }
bool Module::gather() { return Hoist{*this}.gather(); }

}  // Namespace vicious::shader::emit
