// A pixel program's texture reads that pick their own level behind a branch
// the pixels of a 2 x 2 square take differently (one layer of a blended road,
// left out where its weight is 0). The card takes the level from the steps of
// the coordinates to the neighbouring pixels, and a neighbour that went the
// other way may never have made them: the level is anything, and single
// pixels come out wrong (dark dots on a road under headlights). Here the steps
// are taken where the whole square still runs together, at the end of the
// nearest such block before the read, and the read is given them
// (sampleGrad). What makes the coordinates in between, plain arithmetic and
// bounded reads of buffers the program does not write, is made there too; the
// clean-up then makes the two one. A read whose coordinates cannot be made there stays
// as it is, and so does every program without such a read.
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "shader/emit/module.h"
#include "shader/emit/shader.h"

namespace vicious::shader::emit {

struct QuadSteps {
    Module& m;
    std::vector<Effect> effects = m.effects();
    Module::Analysis tree = m.analyze();
    std::vector<size_t> block_of = std::vector<size_t>(m.insts_.size(), SIZE_MAX);

    // More than this for one read's coordinates is not made ahead: every
    // pixel would pay for it, also where none takes the branch.
    static constexpr size_t MOST = 96;

    std::string_view called(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        if (op.kind != Op::Call) return {};
        std::string_view name = m.funcs_[op.n].name;
        if (name.starts_with("dx.op.")) name.remove_prefix(6);
        return name;
    }
    bool picks_level(uint32_t i) const {
        const std::string_view name = called(i);
        return name.starts_with("sample.") || name.starts_with("sampleBias.");
    }

    // For each block, the nearest one every way on from it passes; one past the
    // last block stands for the end of the program.
    std::vector<size_t> after;

    // False when a way through the program does not end.
    bool find_after() {
        const size_t n = m.blocks_.size();
        std::vector<std::vector<size_t>> back(n + 1);
        for (size_t b : tree.rpo) {
            const Succs next = successors(m.blocks_[b].term);
            if (next.len == 0) back[n].push_back(b);
            for (size_t s : next) back[s].push_back(b);
        }
        after = idoms(back, n);
        return std::none_of(tree.rpo.begin(), tree.rpo.end(), [&](size_t b) { return after[b] == SIZE_MAX; });
    }

    // Values that may differ between the four pixels of a square, the blocks
    // whose branch hangs on one, and those between such a branch and where its
    // ways are one again, that place included.
    std::vector<bool> apart, forks, parted;

    void find_apart() {
        const size_t n = m.blocks_.size();
        apart.assign(m.insts_.size(), false);
        forks.assign(n, false);
        parted.assign(n, false);
        const auto differs = [&](V v) { return v.kind == V::Inst && apart[v.i]; };
        std::vector<size_t> stack;
        const auto part = [&](size_t fork) {
            std::vector<bool> seen(n, false);
            const Succs next = successors(m.blocks_[fork].term);
            stack.assign(next.begin(), next.end());
            while (!stack.empty()) {
                const size_t x = stack.back();
                stack.pop_back();
                if (seen[x]) continue;
                seen[x] = parted[x] = true;
                if (x == after[fork]) continue;
                for (size_t s : successors(m.blocks_[x].term)) stack.push_back(s);
            }
        };
        for (bool again = true; again;) {
            again = false;
            for (size_t b : tree.rpo) {
                const auto look = [&](uint32_t i) {
                    if (apart[i]) return;
                    const Op& op = m.insts_[i].op;
                    // (a value joined here differs where the ways here parted)
                    bool now = op.kind == Op::Phi && parted[b];
                    for_each_operand(op, [&](V v) { now |= differs(v); });
                    if (op.kind == Op::Load) now |= m.klass(effects, i) != Effect::Pure;
                    const std::string_view name = called(i);
                    now |= name.starts_with("loadInput") || name.starts_with("attributeAtVertex") ||
                           name.starts_with("isHelperLane") || name.starts_with("coverage") ||
                           name.starts_with("deriv") || name.starts_with("waveGetLaneIndex") ||
                           name.starts_with("wavePrefix") || name.starts_with("rayQuery") ||
                           name.starts_with("atomic") || name.starts_with("bufferUpdateCounter");
                    if (name.starts_with("waveReadLaneFirst") || name.starts_with("waveActive") ||
                        name.starts_with("waveAllTrue") || name.starts_with("waveAnyTrue"))
                        now = false;
                    if (now) apart[i] = again = true;
                };
                for (uint32_t i : m.blocks_[b].phis) look(i);
                for (uint32_t i : m.blocks_[b].body) look(i);
                const auto& t = m.blocks_[b].term;
                if (t && t->kind == Term::CondBr && t->t != t->f && !forks[b] && differs(t->cond)) {
                    forks[b] = again = true;
                    part(b);
                }
            }
        }
    }

    // The blocks the four pixels of a square always run together: those no
    // forking branch decides about.
    std::vector<bool> together() const {
        const size_t n = m.blocks_.size();
        std::vector<bool> whole(n, true), done(n, false);
        std::vector<size_t> stack;
        for (size_t b : tree.rpo)
            if (forks[b]) stack.push_back(b);
        while (!stack.empty()) {
            const size_t b = stack.back();
            stack.pop_back();
            if (done[b]) continue;
            done[b] = true;
            const Succs next = successors(m.blocks_[b].term);
            if (next.len < 2) continue;
            for (size_t s : next)
                for (size_t x = s; x != n && x != after[b]; x = after[x]) {
                    whole[x] = false;
                    stack.push_back(x);
                }
        }
        return whole;
    }

    // How many of a view's coordinates are places in it, by the kind its
    // handle is declared with; 0 when that is not seen.
    size_t places(V handle) const {
        if (handle.kind != V::Inst || called(handle.i) != "annotateHandle") return 0;
        const auto& args = m.insts_[handle.i].op.args;
        if (args.size() != 3 || args[2].kind != V::Const) return 0;
        const Const& props = m.consts_[args[2].i].second;
        if (props.kind != Const::Aggregate || props.of.empty()) return 0;
        switch (uint64_t(m.consts_[props.of[0]].second.x) & 0xff) {
        case 1: case 6: return 1;           // a line, a list of them
        case 2: case 7: return 2;           // a picture, a list of them
        case 4: case 5: case 9: return 3;   // a volume, a cube, a list of cubes
        default: return 0;
        }
    }

    // `v` as it can be had at the end of block `d`.
    std::map<std::pair<size_t, uint32_t>, V> made;
    bool stores = m.stores_to_buffers();
    // Whether instruction `i` may run where the program did not run it:
    // arithmetic that cannot fault, views (their places in the heap are
    // bounded), constants at a fixed place, reads of the host's tables (see
    // led_by_a_read), and reads through a view of the heap, which bounds them.
    bool may_run_early(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        switch (op.kind) {
        case Op::Bin: {
            const Bin b = Bin(op.code);
            return b != Bin::UDiv && b != Bin::URem && (b != Bin::SDiv || !m.int_bits(m.insts_[i].ty));
        }
        case Op::Cast: case Op::Cmp: case Op::Select: case Op::Extract: return true;
        case Op::Call: break;
        default: return false;
        }
        const std::string_view name = called(i);
        if (name.starts_with("rawBufferLoad") || name.starts_with("bufferLoad"))
            return m.fixed_read(i, false) || (!stores && through_heap(i));
        if (m.funcs_[op.n].does != Effect::Pure) return false;
        if (name.starts_with("cbufferLoadLegacy")) return op.args.size() == 3 && op.args[2].kind == V::Const;
        return !name.starts_with("deriv") && !name.starts_with("getDimensions");
    }
    // Whether read `i` goes through a view of the heap, or is of a table's
    // buffer at a root SRV (Module::fence_reads has bounded it).
    bool through_heap(uint32_t i) const {
        const auto& args = m.insts_[i].op.args;
        if (args.size() > 1 && m.root_view(args[1], TABLE_CBV_SPACE).value_or(std::pair{1u, 0u}).first == 0) return true;
        if (args.size() < 2 || args[1].kind != V::Inst || called(args[1].i) != "annotateHandle") return false;
        const auto& of = m.insts_[args[1].i].op.args;
        return of.size() == 3 && of[1].kind == V::Inst && called(of[1].i) == "createHandleFromHeap";
    }
    // Whether a read of the host's tables gets its place from anything the
    // title's buffers or pictures hold: the branch may be what checks it, and
    // the view found without the check could be of another kind.
    bool led_by_a_read(uint32_t i) const {
        std::vector<bool> seen(m.insts_.size(), false);
        std::vector<uint32_t> stack{i};
        bool led = false;
        while (!stack.empty() && !led) {
            const uint32_t x = stack.back();
            stack.pop_back();
            for_each_operand(m.insts_[x].op, [&](V v) {
                if (v.kind != V::Inst || seen[v.i]) return;
                seen[v.i] = true;
                const std::string_view name = called(v.i);
                led |= (name.starts_with("rawBufferLoad") || name.starts_with("bufferLoad") || name.starts_with("sample") ||
                        name.starts_with("texture")) && !m.fixed_read(v.i, false);
                stack.push_back(v.i);
            });
        }
        return led;
    }
    // A value joined from the two sides of one branch, as the choice between
    // them it is: the branch's condition, and what each side gives.
    struct Choice {
        V cond, yes, no;
    };
    std::optional<Choice> choice(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        const size_t at = block_of[i], fork = tree.idom[at];
        const auto& t = m.blocks_[fork].term;
        if (op.incoming.size() != 2 || at == 0 || !t || t->kind != Term::CondBr || t->t == t->f) return std::nullopt;
        const auto from = [&](size_t x, size_t side) {
            if (side == at) return x == fork;
            return tree.preds[side].size() == 1 && !tree.dominates(at, x) && tree.dominates(side, x);
        };
        for (const size_t k : {0u, 1u})
            if (from(op.incoming[k].second, t->t) && from(op.incoming[1 - k].second, t->f))
                return Choice{t->cond, op.incoming[k].first, op.incoming[1 - k].first};
        return std::nullopt;
    }
    // What of `v` is made after `d`, in the order it is needed; false when
    // something of it cannot be made at `d`, or it is too much.
    bool missing(V v, size_t d, std::vector<uint32_t>& list, size_t deep = 0) const {
        if (v.kind != V::Inst) return true;
        const size_t b = v.i < block_of.size() ? block_of[v.i] : SIZE_MAX;
        if (b == SIZE_MAX) return false;
        if (tree.dominates(b, d) || made.contains({d, v.i})) return true;
        if (std::find(list.begin(), list.end(), v.i) != list.end()) return true;
        if (deep + list.size() >= MOST) return false;
        bool whole = true;
        if (m.insts_[v.i].op.kind == Op::Phi) {
            const auto c = choice(v.i);
            whole = c && missing(c->cond, d, list, deep + 1) && missing(c->yes, d, list, deep + 1) &&
                    missing(c->no, d, list, deep + 1);
        } else {
            if (!may_run_early(v.i)) return false;
            for_each_operand(m.insts_[v.i].op, [&](V x) { whole = whole && missing(x, d, list, deep + 1); });
            whole = whole && !(m.fixed_read(v.i, false) && led_by_a_read(v.i));
        }
        if (!whole || list.size() >= MOST) return false;
        list.push_back(v.i);
        return true;
    }
    V there(V v, size_t d) const {
        if (v.kind != V::Inst) return v;
        const auto it = made.find({d, v.i});
        return it == made.end() ? v : it->second;
    }

    bool run() {
        bool any = false;
        for (size_t b : tree.rpo) {
            for (uint32_t i : m.blocks_[b].phis) block_of[i] = b;
            for (uint32_t i : m.blocks_[b].body) block_of[i] = b, any |= picks_level(i);
        }
        if (!any) return false;
        if (!find_after()) return false;
        find_apart();
        const std::vector<bool> whole = together();
        any = false;
        std::map<std::pair<size_t, V>, std::pair<V, V>> steps;
        const Ty f32 = m.float_(), i32 = m.int_(32);
        for (size_t b : tree.rpo) {
            if (whole[b]) continue;
            size_t d = b;
            while (!whole[d]) d = tree.idom[d];
            std::vector<uint32_t> body = std::move(m.blocks_[b].body);
            m.blocks_[b].body.clear();
            for (uint32_t i : body) {
                if (picks_level(i)) any |= give_steps(i, b, d, steps, f32, i32);
                m.blocks_[b].body.push_back(i);
            }
        }
        return any;
    }

    // Read `i` of block `b`, made with the steps its coordinates have at the
    // end of block `d`.
    bool give_steps(uint32_t i, size_t b, size_t d, std::map<std::pair<size_t, V>, std::pair<V, V>>& steps, Ty f32,
                    Ty i32) {
        // sample: code, view, sampler, 4 coordinates, 3 offsets, (bias,) least level
        const std::vector<V> old = m.insts_[i].op.args;
        const bool bias = called(i).starts_with("sampleBias.");
        const std::string kind(called(i).substr(bias ? 11 : 7));
        const size_t n = old.size() == (bias ? 12u : 11u) ? places(old[1]) : 0;
        if (n == 0) return false;
        std::vector<uint32_t> list;
        for (size_t k = 0; k < n; ++k)
            if (!missing(old[3 + k], d, list)) return false;
        for (uint32_t x : list) {
            Op op = m.insts_[x].op;
            const Ty ty = m.insts_[x].ty;
            if (op.kind == Op::Phi) {
                const Choice c = *choice(x);
                op = Op{Op::Select};
                op.a = c.cond, op.b = c.yes, op.c = c.no;
            }
            map_operands(op, [&](V v) { return there(v, d); });
            made.emplace(std::pair{d, x}, m.push(d, ty, std::move(op)));
        }
        const V none = m.undef(f32);
        std::vector<V> by(6, none);
        for (size_t k = 0; k < n; ++k) {
            const V at = there(old[3 + k], d);
            auto it = steps.find({d, at});
            if (it == steps.end()) {
                const V x = V::func(m.dx_func("derivCoarseX.f32", Attr::ReadNone, f32, {f32}));
                const V y = V::func(m.dx_func("derivCoarseY.f32", Attr::ReadNone, f32, {f32}));
                const V dx = m.call(d, x, {m.i32(83), at}), dy = m.call(d, y, {m.i32(84), at});
                it = steps.emplace(std::pair{d, at}, std::pair{dx, dy}).first;
            }
            by[k] = it->second.first;
            by[3 + k] = it->second.second;
        }
        if (bias) {
            const V exp = V::func(m.dx_func("unary.f32", Attr::ReadNone, f32, {f32}));
            const V scale = m.call(b, exp, {m.i32(21), old[10]});  // 2^bias
            for (V& v : by)
                if (v != none) v = m.bin(b, Bin::Mul, v, scale);
        }
        std::vector<Ty> params{m.type_of(old[1]), m.type_of(old[2])};
        params.insert(params.end(), 4, f32);
        params.insert(params.end(), 3, i32);
        params.insert(params.end(), 7, f32);
        Op& op = m.insts_[i].op;
        const uint32_t f = m.dx_func("sampleGrad." + kind, Attr::ReadOnly, m.insts_[i].ty, params);
        op.n = f;
        op.args.assign(1, m.i32(63));
        op.args.insert(op.args.end(), old.begin() + 1, old.begin() + 10);
        op.args.insert(op.args.end(), by.begin(), by.end());
        op.args.push_back(old.back());
        return true;
    }
};

bool Module::quad_steps() { return QuadSteps{*this}.run(); }

// DXIL calls both by the name of all operations of one number, as it does a
// square root, and tells them apart by their code. Our name for them says to
// the passes that they look at the neighbouring pixels.
void Module::name_steps() {
    const Ty f32 = float_();
    for (const char* ours : {"dx.op.derivCoarseX.f32", "dx.op.derivCoarseY.f32"}) {
        const auto it = func_ids_.find(ours);
        if (it == func_ids_.end()) continue;
        const uint32_t was = it->second;
        const uint32_t now = dx_func("unary.f32", Attr::ReadNone, f32, {f32});
        for (Inst& inst : insts_)
            if (inst.op.kind == Op::Call && inst.op.n == was) inst.op.n = now;
    }
    drop_unused_functions();
}

}  // namespace vicious::shader::emit
