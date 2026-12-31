// Dot chant's hide painting sniffs that pick their own height at tail of path fork dots of 2 x 2 square grab
// differently (one middle man of blended road, walked off out where weight 0). Fire spirit grabs height from steps of
// coordinates to neighbouring dots, and neighbour that trotted other way no moon knapped them: height any bone, and
// single dots wander in out bad paw (dark dots on road under headlights). This rock steps grabbed where full belly
// square still gallops in one pack, at dusk of nearest such boulder before sniff, and sniff tossed them (sampleGrad).
// What knaps coordinates in betwixt, plain arithmetic and bounded sniffs of baskets chant no scratch, knapped that
// rock too; clean-up next sun knaps two one. Chant without such sniff stays as it. (Where stone itself no can hack up
// trail, just how far it leans: of limbs that that rock, by what done to them behind; what wandered in out of hole in
// ground leans nowhere. Four hunters all this rock: own lean tallys, empty paw drags.)
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "shader/emit/env.h"
#include "shader/emit/module.h"
#include "shader/emit/shader.h"

namespace vicious::shader::emit {

struct QuadSteps {
    Module& m;
    std::vector<Effect> effects = m.effects();
    Module::Analysis tree = m.analyze();
    std::vector<size_t> block_of = std::vector<size_t>(m.insts_.size(), SIZE_MAX);

    // More than this for one sniff's coordinates no knapped up trail: each dot pay for it, also where empty paw grabs
    // path fork.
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

    // For each boulder, nearest one each way on from it dances; one past tail boulder stands for dusk of chant.
    std::vector<size_t> after;

    // No when way thru chant no dusk.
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

    // Berrys that differ betwixt four dots of square, boulders whose path fork hangs on one, and those betwixt such
    // path fork and where ways one one more sun, that plant included.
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
                    // (berry joined this rock differs where ways this rock parted)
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

    // Boulders four dots of square each moon gallop in one pack: those no forking path fork decides about.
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

    // How many of window hole's coordinates plants in it, by clan grip declared with; 0 when that no spied.
    size_t places(V handle) const {
        if (handle.kind != V::Inst || called(handle.i) != "annotateHandle") return 0;
        const auto& args = m.insts_[handle.i].op.args;
        if (args.size() != 3 || args[2].kind != V::Const) return 0;
        const Const& props = m.consts_[args[2].i].second;
        if (props.kind != Const::Aggregate || props.of.empty()) return 0;
        switch (uint64_t(m.consts_[props.of[0]].second.x) & 0xff) {
        case 1: case 6: return 1;           // Scratch, trail of them
        case 2: case 7: return 2;           // Painting, trail of them
        case 4: case 5: case 9: return 3;   // a volume, a cube, a list of cubes
        default: return 0;
        }
    }

    // `v` as it can at dusk of boulder `d`.
    std::map<std::pair<size_t, uint32_t>, V> made;
    bool stores = m.stores_to_buffers();
    // If so grunt `i` gallop where chant no gallop it: arithmetic that no can stumble, window holes (their plants in
    // meat pile bounded), never changing stones at fixed plant, sniffs of big tribe's stone tables (spy
    // led_by_a_read), and sniffs thru window hole of meat pile, that bounds them.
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
    // If so sniff `i` trots thru window hole of meat pile, or of stone table's basket at root SRV
    // (Module::fence_reads bounded it).
    bool through_heap(uint32_t i) const {
        const auto& args = m.insts_[i].op.args;
        if (args.size() > 1 && m.root_view(args[1], TABLE_CBV_SPACE).value_or(std::pair{1u, 0u}).first == 0) return true;
        if (args.size() < 2 || args[1].kind != V::Inst || called(args[1].i) != "annotateHandle") return false;
        const auto& of = m.insts_[args[1].i].op.args;
        return of.size() == 3 && of[1].kind == V::Inst && called(of[1].i) == "createHandleFromHeap";
    }
    // If so sniff of big tribe's stone tables snatches plant from any bone big beast's baskets or paintings clutch:
    // path fork what sniffs it, and window hole dug out without sniff of other clan.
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
    // Them it: path fork's maybe, and what each flank tosses.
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
    // What of `v` knapped behind `d`, in marching order it hungered for; no when some bone of it no can knapped at
    // `d`, or it too much.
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

    // (How far a stone leans, to next hunter across and down; `known`: whether any of it was seen, not only guessed.)
    struct Lean {
        V by[2];
        bool known = false;
    };
    static constexpr size_t MOST_LEANS = 64;
    std::map<std::pair<size_t, V>, Lean> seen_leans;                    // Squinted at, at dusk of floor
    std::map<std::tuple<size_t, size_t, uint32_t>, Lean> told_leans;    // Told on floor, from those of other
    size_t reading = 0;                                                  // Floor of sniff in hand
    bool behind = false;  // Told at tail of all that on floor: no swing for sniff that stands on it

    bool is(uint32_t i, std::string_view name, uint32_t code) const {
        const auto& args = m.insts_[i].op.args;
        return called(i) == name && !args.empty() && args[0].kind == V::Const &&
               m.consts_[args[0].i].second.kind == Const::Int && m.consts_[args[0].i].second.x == int64_t(code);
    }
    bool leans_apart(V v) const { return v.kind == V::Inst && v.i < apart.size() && apart[v.i]; }
    bool stands_at(V v, size_t d) const {
        return v.kind != V::Inst || (v.i < block_of.size() && block_of[v.i] != SIZE_MAX && tree.dominates(block_of[v.i], d));
    }
    // What stone `i` hack from that leans with it; `bits`: also pebbles that stone's.
    bool cut_from(uint32_t i, std::vector<V>& of) const {
        const Op& op = m.insts_[i].op;
        const Ty f32 = m.insts_[i].ty;
        const auto stone = [&](V v) { return m.type_of(v) == f32; };
        switch (op.kind) {
        case Op::Bin:
            if (Bin(op.code) != Bin::Add && Bin(op.code) != Bin::Sub && Bin(op.code) != Bin::Mul && Bin(op.code) != Bin::SDiv)
                return false;
            of = {op.a, op.b};
            return !m.int_bits(m.insts_[i].ty);
        case Op::Cast:
            of = {op.a};
            return Cast(op.code) == Cast::Bitcast;
        case Op::Select: of = {op.b, op.c}; return stone(op.b);
        case Op::Phi:
            for (const auto& [v, from] : op.incoming) of.push_back(v);
            return true;
        case Op::Call:
            if (is(i, "tertiary.f32", 46)) return of = {op.args[1], op.args[2], op.args[3]}, true;
            if (is(i, "unary.f32", 22) || is(i, "unary.f32", 6) || is(i, "unary.f32", 7)) return of = {op.args[1]}, true;
            if (is(i, "binary.f32", 35) || is(i, "binary.f32", 36)) return of = {op.args[1], op.args[2]}, true;
            return false;
        default: return false;
        }
    }
    // Squint before hacking: if so lean of `v` can told from floor `d`, and at what price. `known` one time limb that
    // rock.
    bool can_tell(V v, size_t d, size_t here, std::vector<uint32_t>& on_way, bool& known) const {
        if (!leans_apart(v)) return true;
        if (stands_at(v, d)) return known = true;
        if (std::find(on_way.begin(), on_way.end(), v.i) != on_way.end()) return true;
        if (on_way.size() >= MOST_LEANS) return false;
        on_way.push_back(v.i);
        std::vector<V> of;
        if (!cut_from(v.i, of)) return true;
        const Op& op = m.insts_[v.i].op;
        for (size_t k = 0; k < of.size(); ++k) {
            // (Deer path that trots round on sniff's own floor: told just at tail of sniff, too late.)
            const size_t at = op.kind == Op::Phi ? op.incoming[k].second : here;
            if (op.kind == Op::Phi && at == reading) return false;
            if (!can_tell(of[k], d, at, on_way, known)) return false;
        }
        return true;
    }
    V step(size_t at, Bin op, V x, V y) {
        const V none = m.f32(0);
        if (op == Bin::Add && x == none) return y;
        if ((op == Bin::Add || op == Bin::Sub) && y == none) return x;
        if ((op == Bin::Mul || op == Bin::SDiv) && x == none) return none;
        return m.bin(at, op, x, y);
    }
    V pick(size_t at, V c, V x, V y) { return x == y ? x : m.select(at, c, x, y); }
    Lean seen_lean(V v, size_t d) {
        const auto it = seen_leans.find({d, v});
        if (it != seen_leans.end()) return it->second;
        const Ty f32 = m.float_();
        const V at = m.type_of(v) == f32 ? v : m.cast(d, Cast::Bitcast, v, f32);
        return seen_leans.emplace(std::pair{d, v}, card_lean(at, d)).first->second;
    }
    Lean card_lean(V v, size_t at) {
        const Ty f32 = m.float_();
        Lean out{.by = {}, .known = true};
        for (uint32_t way = 0; way < 2; ++way) {
            const V f = V::func(m.dx_func(way ? "derivCoarseY.f32" : "derivCoarseX.f32", Attr::ReadNone, f32, {f32}));
            out.by[way] = m.call(at, f, {m.i32(83 + way), v});
        }
        return out;
    }
    // Lean of `v` told at dusk of floor `here`, from what spied on floor `d` (can_tell howled out yes).
    Lean lean(V v, size_t d, size_t here) {
        const Lean flat{.by = {m.f32(0), m.f32(0)}};
        if (!leans_apart(v)) return flat;
        if (stands_at(v, d)) return seen_lean(v, d);
        const std::tuple key{here + (behind ? m.blocks_.size() : 0), d, v.i};
        if (const auto it = told_leans.find(key); it != told_leans.end()) return it->second;
        std::vector<V> of;
        if (!cut_from(v.i, of)) return flat;
        const Op op = m.insts_[v.i].op;
        const Ty f32 = m.float_();
        Lean out = flat;
        if (op.kind == Op::Phi) {
            const size_t home = block_of[v.i];
            const std::tuple own{SIZE_MAX, d, v.i};
            if (const auto it = told_leans.find(own); it != told_leans.end()) return it->second;
            for (V& by : out.by) by = m.phi(home, f32);
            told_leans[own] = out;  // (it wander in round to itself)
            std::vector<std::pair<V, size_t>> ways[2];
            const bool was = std::exchange(behind, true);
            for (const auto& [x, from] : op.incoming) {
                const Lean l = lean(x, d, from);
                for (size_t way = 0; way < 2; ++way) ways[way].push_back({l.by[way], from});
            }
            behind = was;
            for (size_t way = 0; way < 2; ++way) m.set_phi(out.by[way], std::move(ways[way]));
            return out;
        }
        std::vector<Lean> l;
        for (V x : of) l.push_back(lean(x, d, here));
        const auto as_stone = [&](V x) { return m.type_of(x) == f32 ? x : m.cast(here, Cast::Bitcast, x, f32); };
        const auto product = [&](size_t way) {  // x' y + y' x
            return step(here, Bin::Add, step(here, Bin::Mul, l[0].by[way], of[1]), step(here, Bin::Mul, l[1].by[way], of[0]));
        };
        std::optional<V> first;  // That of two it
        if (op.kind == Op::Select) first = op.a;
        else if (is(v.i, "binary.f32", 35) || is(v.i, "binary.f32", 36)) first = m.cmp(here, pred::OEQ, v, of[0]);
        else if (is(v.i, "unary.f32", 7)) first = m.cmp(here, pred::OEQ, v, of[0]);  // Not hack at 0 nor 1
        else if (is(v.i, "unary.f32", 6)) first = m.cmp(here, pred::OLT, of[0], m.f32(0));
        for (size_t way = 0; way < 2; ++way) {
            V& by = out.by[way];
            const V x = l[0].by[way];
            if (op.kind == Op::Cast) by = x;
            else if (op.kind == Op::Select || is(v.i, "binary.f32", 35) || is(v.i, "binary.f32", 36))
                by = pick(here, *first, x, l[1].by[way]);
            else if (is(v.i, "unary.f32", 22)) by = x;
            else if (is(v.i, "unary.f32", 7)) by = pick(here, *first, x, m.f32(0));
            else if (is(v.i, "unary.f32", 6)) by = pick(here, *first, step(here, Bin::Sub, m.f32(0), x), x);
            else if (op.kind == Op::Call) by = step(here, Bin::Add, product(way), l[2].by[way]);
            else if (Bin(op.code) == Bin::Mul) by = product(way);
            else if (Bin(op.code) == Bin::SDiv)  // (x' - v y') / y
                by = step(here, Bin::SDiv, step(here, Bin::Sub, x, step(here, Bin::Mul, l[1].by[way], as_stone(v))), of[1]);
            else by = step(here, Bin(op.code), x, l[1].by[way]);
        }
        return told_leans[key] = out;
    }
    // Leans for `n` plants of sniff on floor `b`; empty paw where empty paw of them ever spied.
    bool told_steps(const std::vector<V>& old, size_t n, size_t b, size_t d, std::vector<V>& by) {
        bool known = false;
        reading = b;
        std::vector<uint32_t> on_way;
        for (size_t k = 0; k < n; ++k)
            if (!can_tell(old[3 + k], d, b, on_way, known)) return false;
        if (!known) return false;
        std::vector<Lean> told, card;
        for (size_t k = 0; k < n; ++k) told.push_back(lean(old[3 + k], d, b)), card.push_back(card_lean(old[3 + k], b));
        std::optional<V> all_here;
        for (const Lean& l : card)
            for (V x : l.by) {
                const V some = m.cmp(b, pred::UNE, x, m.f32(0));
                all_here = all_here ? m.bin(b, Bin::Or, *all_here, some) : some;
            }
        for (size_t k = 0; k < n; ++k)
            for (size_t way = 0; way < 2; ++way) by[way * 3 + k] = pick(b, *all_here, card[k].by[way], told[k].by[way]);
        return true;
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

    // Sniff `i` of boulder `b`, knapped with steps coordinates at dusk of boulder `d`.
    bool give_steps(uint32_t i, size_t b, size_t d, std::map<std::pair<size_t, V>, std::pair<V, V>>& steps, Ty f32,
                    Ty i32) {
        // Taste: code, window hole, taster, 4 coordinates, 3 step counts, (bias,) least height
        const std::vector<V> old = m.insts_[i].op.args;
        const bool bias = called(i).starts_with("sampleBias.");
        const std::string kind(called(i).substr(bias ? 11 : 7));
        const size_t n = old.size() == (bias ? 12u : 11u) ? places(old[1]) : 0;
        if (n == 0) return false;
        std::vector<uint32_t> list;
        bool ahead = true;
        for (size_t k = 0; k < n && ahead; ++k) ahead = missing(old[3 + k], d, list);
        const V none = m.undef(f32);
        std::vector<V> by(6, none);
        if (!ahead) {
            static const bool on = switch_set("VICIOUS_STEP_J8");
            if (!on) return false;
            list.clear();
            if (!told_steps(old, n, b, d, by)) return false;
        }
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
        for (size_t k = 0; k < n && ahead; ++k) {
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

// DXIL shouts both by call sound of all operations of one tally, as it square root, and tells them apart by their
// code. Our call sound for them howls out to dances that they squint at neighbouring dots.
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

}  // Namespace vicious::shader::emit
