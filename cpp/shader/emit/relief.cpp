// Fewer numbers held at once. The console code reads what a pixel is given long
// before it uses it; a card with few registers a lane runs fewer lanes side by
// side for each number a program holds. An input's read, and the casts of values,
// move down to the nearest block on every way to their uses, never into a loop,
// and there to right before the first of them.
// Exact: what moves reads no memory and looks at no other lane, so it gives the
// same bits wherever it runs.
#include <algorithm>
#include <vector>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {
constexpr size_t NOWHERE = SIZE_MAX;
}  // namespace

struct Relief {
    Module& m;
    Module::Analysis tree;
    std::vector<uint32_t> depth;    // the loops round each block
    std::vector<size_t> block_of;   // of each instruction

    explicit Relief(Module& of) : m(of), tree(of.analyze()), depth(of.blocks_.size(), 0) {
        for (const size_t b : tree.rpo)
            for (const size_t h : successors(m.blocks_[b].term)) {
                if (!tree.dominates(h, b)) continue;
                std::vector<bool> in(m.blocks_.size(), false);
                in[h] = true;
                std::vector<size_t> next{b};
                while (!next.empty()) {
                    const size_t x = next.back();
                    next.pop_back();
                    if (in[x]) continue;
                    in[x] = true;
                    next.insert(next.end(), tree.preds[x].begin(), tree.preds[x].end());
                }
                for (size_t x = 0; x < in.size(); ++x) depth[x] += in[x] ? 1 : 0;
            }
        place();
    }

    void place() {
        block_of.assign(m.insts_.size(), NOWHERE);
        for (const size_t b : tree.rpo) {
            for (const uint32_t i : m.blocks_[b].phis) block_of[i] = b;
            for (const uint32_t i : m.blocks_[b].body) block_of[i] = b;
        }
    }

    size_t meet(size_t a, size_t b) const {
        while (!tree.dominates(a, b)) a = tree.idom[a];
        return a;
    }

    bool sinks(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        if (op.kind == Op::Cast) return Cast(op.code) == Cast::Bitcast && op.a.kind == V::Inst;
        return op.kind == Op::Call && m.funcs_[op.n].name.starts_with("dx.op.loadInput") &&
               std::none_of(op.args.begin(), op.args.end(), [](V v) { return v.kind == V::Inst; });
    }

    bool sink() {
        // Where each value is used: the block of every use (a join's at the end of the way it comes by).
        std::vector<size_t> to(m.insts_.size(), NOWHERE);
        const auto use = [&](V v, size_t b) {
            if (v.kind != V::Inst || block_of[v.i] == NOWHERE) return;
            to[v.i] = to[v.i] == NOWHERE ? b : meet(to[v.i], b);
        };
        bool moved = false;
        std::vector<std::vector<uint32_t>> arrived(m.blocks_.size());
        for (size_t k = tree.rpo.size(); k-- > 0;) {
            const size_t b = tree.rpo[k];
            for (const size_t s : successors(m.blocks_[b].term))
                for (const uint32_t p : m.blocks_[s].phis)
                    for (const auto& [v, from] : m.insts_[p].op.incoming)
                        if (from == b) use(v, b);
        }
        for (const size_t b : tree.rpo) {
            if (const auto& t = m.blocks_[b].term; t && t->kind == Term::CondBr) use(t->cond, b);
            for (const uint32_t i : m.blocks_[b].body)
                if (!sinks(i)) for_each_operand(m.insts_[i].op, [&](V v) { use(v, b); });
        }
        // From the last to the first, so that a cast goes before the read it is of.
        for (size_t k = tree.rpo.size(); k-- > 0;) {
            const size_t b = tree.rpo[k];
            std::vector<uint32_t>& body = m.blocks_[b].body;
            std::vector<uint32_t> kept;
            for (size_t n = body.size(); n-- > 0;) {
                const uint32_t i = body[n];
                if (!sinks(i)) {
                    kept.push_back(i);
                    continue;
                }
                size_t at = to[i];
                if (at == NOWHERE) at = b;
                while (at != b && depth[at] > depth[b]) at = tree.idom[at];
                if (!tree.dominates(b, at)) at = b;
                for_each_operand(m.insts_[i].op, [&](V v) { use(v, at); });
                arrived[at].push_back(i);
                moved |= at != b;
            }
            std::reverse(kept.begin(), kept.end());
            body = std::move(kept);
        }
        // Each before the first in its block that reads it, else at the end.
        std::vector<bool> waits(m.insts_.size(), false);
        for (size_t b = 0; b < m.blocks_.size(); ++b) {
            if (arrived[b].empty()) continue;
            for (const uint32_t i : arrived[b]) waits[i] = true;
            std::vector<uint32_t> out;
            const auto give = [&](auto& self, uint32_t i) -> void {
                for_each_operand(m.insts_[i].op, [&](V v) {
                    if (v.kind == V::Inst && waits[v.i]) {
                        waits[v.i] = false;
                        self(self, v.i);
                        out.push_back(v.i);
                    }
                });
            };
            for (const uint32_t i : m.blocks_[b].body) {
                give(give, i);
                out.push_back(i);
            }
            for (size_t n = arrived[b].size(); n-- > 0;) {
                const uint32_t i = arrived[b][n];
                if (!waits[i]) continue;
                waits[i] = false;
                give(give, i);
                out.push_back(i);
            }
            moved |= out != m.blocks_[b].body;
            m.blocks_[b].body = std::move(out);
        }
        if (moved) place();
        return moved;
    }
};

bool Module::sink_inputs() { return !blocks_.empty() && Relief(*this).sink(); }

}  // namespace vicious::shader::emit
