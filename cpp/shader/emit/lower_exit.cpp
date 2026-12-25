// The lowering's block ends and joins: branches, loop counts and their
// limit, critical-edge blocks, the edges over which a join is read, and the
// joins' incoming values (see lower.h).
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "shader/emit/lower.h"
#include "shader/emit/notes.h"

namespace vicious::shader::emit {

using ir::ExitKind;

namespace {

// A condition (Bool, holds) as one word, and a list of them as a set
// (sorted, once each): the form Bools::meet searches, which neither order
// nor repeats change.
uint64_t condition_word(Bool b, bool holds) { return uint64_t(b) << 1 | uint64_t(holds); }

std::vector<uint64_t> condition_set(const std::vector<std::pair<Bool, bool>>& all) {
    std::vector<uint64_t> w;
    w.reserve(all.size());
    for (const auto& [b, holds] : all) w.push_back(condition_word(b, holds));
    std::sort(w.begin(), w.end());
    w.erase(std::unique(w.begin(), w.end()), w.end());
    return w;
}

// The condition sets one join was already walked back with. "Some set kept
// holds only conditions of `known`" is looked up by the subsets of `known`
// (at most 2^4 of them) instead of by every set kept.
struct Walked {
    std::unordered_set<std::vector<uint64_t>, ConditionsHash> sets;

    bool covers(const std::vector<uint64_t>& known) const {
        if (sets.empty()) return false;
        const size_t n = known.size();
        if (n <= 10) {
            std::vector<uint64_t> sub;
            sub.reserve(n);
            for (uint32_t pick = 0; pick < (1u << n); ++pick) {
                sub.clear();
                for (size_t j = 0; j < n; ++j)
                    if (pick >> j & 1) sub.push_back(known[j]);
                if (sets.contains(sub)) return true;
            }
            return false;
        }
        for (const auto& d : sets)
            if (std::includes(known.begin(), known.end(), d.begin(), d.end())) return true;
        return false;
    }
};

}  // namespace

size_t ConditionsHash::operator()(const std::vector<uint64_t>& v) const {
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint64_t x : v) h = (h ^ x) * 0x100000001b3ull;
    return size_t(h);
}

void Lower::exit(size_t b) {
    const auto& blk = x.p.blocks[b];
    const size_t offset = blk.insts.empty() ? blk.offset : blk.insts.back().machine.offset;
    auto refused_at = [&](auto&& f) -> decltype(f()) {
        try {
            return f();
        } catch (const Refused& r) {
            throw unsupported(offset, r.why);
        }
    };
    const structure::LaneExit ex = x.st.exits[b];
    Term term;
    switch (ex.kind) {
    case ExitKind::Jump: {
        const size_t t = ex.taken;
        if (const auto own = limit_count.find(t); own != limit_count.end() && rpo[t] <= rpo[b]) {
            // (the limit was tested at the loop's own way out: `limit_ways`)
            counters.at(t).second.emplace_back(own->second, cur);
            term = Term::br(block_[t].value());
        } else if (counters.contains(t) && rpo[t] <= rpo[b]) {
            const V ok = count_iteration(t, pred::IULT);
            const size_t abort_ = abort_block();
            term = Term::cond_br(ok, block_[t].value(), abort_);
        } else {
            enter_loop(t, cur);
            term = Term::br(block_[t].value());
        }
        break;
    }
    case ExitKind::Branch: {
        const Bool when = ex.when;
        size_t taken = ex.taken, not_taken = ex.not_taken;
        // A negated condition branches the other way round.
        V cond;
        Atom top;
        Bool lo = structure::kFalse, hi = structure::kFalse;
        if (is_wide(x.st, b)) {
            cond = refused_at([&] { return wave_wide(b, when); });
        } else if (x.st.bools.node(when, top, lo, hi) && lo == structure::kTrue && hi == structure::kFalse) {
            cond = refused_at([&] { return atom(top, cur); });
            std::swap(taken, not_taken);
        } else {
            cond = refused_at([&] { return boolean(when, cur); });
        }
        // Behind a branch a stripped form left out, a wave with no lane left takes
        // the way out of the loop (`ir::ways`), whatever the branch tests. Only in
        // the loops of the region: one around the branch itself goes on.
        // (The branch whose region holds the loop, the innermost such around `b`: a
        // branch nested in the loop's body may hold the loop's test but not its
        // header, and a wave gone at the outer one is gone there too.)
        const std::optional<ir::Way> way = b < ways.size() ? ways[b] : std::nullopt;
        std::optional<size_t> site;
        if (way) {
            for (size_t k = 0; k < left.size(); ++k) {
                if (!(left[k].region[b] && left[k].region[way->header])) continue;
                if (rpo[left[k].block] == SIZE_MAX) continue;
                // (the last of the deepest, as max_by_key)
                if (!site || rpo[left[k].block] >= rpo[left[*site].block]) site = k;
            }
        }
        std::optional<Gone> g;
        if (site) g = refused_at([&] { return gone_site(*site); });
        // (a wave gone at an early-out ended there)
        if (g && !(!g->ended || (site && alone(*site)))) g.reset();
        if (way && site && g) {
            const size_t k = *site;
            // Each lane that was out of EXEC at the branch goes that way on
            // its own where no one can tell (`alone`): a loop kept going by a
            // mask ("no lane has found its end yet") has no end for a lane in
            // no mask. Else the wave goes when it is gone.
            const bool alone_ = alone(k);
            // A way against the lane's own mask bit takes it into code whose
            // masks count it in from then on: only where nothing reads masks
            // but guards, and nothing follows the region.
            if (way->against && !(alone_ && left[k].ends))
                throw unsupported(offset, "a loop a lane outside its masks cannot leave by them");
            const V out = alone_ ? g->leaves : g->gone;
            // A scalar test: its SCC is then what sends the lane that way, for
            // whatever else reads it (the path conditions of the blocks behind
            // the branch say so of every lane that comes that way).
            Atom a;
            Bool alo = structure::kFalse, ahi = structure::kFalse;
            if (x.st.bools.node(when, a, alo, ahi) && a.kind == AtomKind::Uniform &&
                ((alo == structure::kFalse && ahi == structure::kTrue) ||
                 (alo == structure::kTrue && ahi == structure::kFalse))) {
                const Value scc = a.a;
                const auto db = def_block.find(scc);
                const auto vv = vals.find(scc);
                if (db != def_block.end() && db->second == b && !phi_at.contains(scc) && vv != vals.end() &&
                    vv->second.kind == Val::Bit) {
                    // (`when` is the atom, or its opposite; `taken` here is where
                    // the lane goes when the lowered condition holds)
                    const bool set = (ahi == structure::kTrue) == (way->to == ex.taken);
                    const V forced = s.m.bool_(set);
                    const V v = s.m.select(cur, out, forced, vv->second.v);
                    vals[scc] = Val::bit(v);
                }
            }
            if (way->to == taken) {
                cond = s.m.bin(cur, Bin::Or, cond, out);
            } else {
                const V t = s.m.bool_(true);
                const V stay = s.m.bin(cur, Bin::Xor, out, t);
                cond = s.m.bin(cur, Bin::And, cond, stay);
            }
        }
        // A back edge is taken only below the iteration limit.
        auto back = [&](size_t to) { return counters.contains(to) && rpo[to] <= rpo[b]; };
        // (No `xor` of a compare: a loop exit testing one hung the AMD driver.)
        if (back(taken)) {
            const V ok = count_iteration(taken, pred::IULT);
            cond = s.m.bin(cur, Bin::And, cond, ok);
        } else if (back(not_taken)) {
            const V stop = count_iteration(not_taken, pred::IUGE);
            cond = s.m.bin(cur, Bin::Or, cond, stop);
        }
        // The way out the limit takes in a loop whose back edge has no test.
        if (const auto l = limit_ways.find(b); l != limit_ways.end()) {
            const bool out = taken == l->second.out;
            if (l->second.counted) {
                const V limit = count_iteration(l->second.header, out ? pred::IUGE : pred::IULT);
                cond = s.m.bin(cur, out ? Bin::Or : Bin::And, cond, limit);
            }
            // (a lane stopped in a loop inside this one)
            if (b < nest.size() && nest[b]) {
                const V z = s.m.i32(0);
                const V held = s.m.cmp(cur, out ? pred::NE : pred::EQ, *stopped_in[b], z);
                cond = s.m.bin(cur, out ? Bin::Or : Bin::And, cond, held);
            }
        }
        // Critical edges get a block of their own, so loops have dedicated
        // exits and preheaders as DXC emits them.
        const size_t t = edge(b, taken);
        const size_t f = edge(b, not_taken);
        for (const auto& [to, via] : {std::pair{taken, t}, std::pair{not_taken, f}}) {
            if (!back(to)) {
                // From an edge block, or from here.
                enter_loop(to, block_[to] == std::optional<size_t>{via} ? cur : via);
            }
        }
        term = Term::cond_br(cond, t, f);
        break;
    }
    case ExitKind::End:
        if (s.pixel && !exported[b] && !has_done_export(b)) {
            // A lane leaving without its final export was killed.
            const V t = s.m.bool_(true);
            notes().kills = true;
            s.op(cur, "discard", Attr::NoUnwind, s.t.void_, 82, {t});
        }
        term = Term::ret();
        break;
    case ExitKind::Indirect:
        throw unsupported(offset, "an indirect jump");
    }
    s.m.terminate(cur, term);
}

// A forward edge into loop header `to` (from DXIL block `via`) starts its
// count at 0.
void Lower::enter_loop(size_t to, size_t via) {
    const auto it = counters.find(to);
    if (it != counters.end()) {
        const V z = s.m.i32(0);
        it->second.second.emplace_back(z, via);
    }
}

// A back edge to header `to` (a back edge keeps its block, no critical-edge
// block): the count goes up; the result compares it with LOOP_LIMIT by `p`
// (below: go on; at or above: stop).
V Lower::count_iteration(size_t to, uint8_t p) {
    const size_t c = cur;
    const V phi = counters.at(to).first;
    const V one = s.m.i32(1);
    const V next = s.m.bin(c, Bin::Add, phi, one);
    // Every loop runs to its own exit; the guard (LOOP_LIMIT) only ends a
    // loop that never meets it (a count read from a buffer the host has not
    // got yet, say).
    const V lim = s.m.i32(LOOP_LIMIT);
    const V over = s.m.cmp(c, p, next, lim);
    if (const auto l = limit_ways.find(cur_ir); l != limit_ways.end() && l->second.counted && l->second.header == to)
        limit_count[to] = next;
    else
        counters.at(to).second.emplace_back(next, cur);
    if (cur_ir < nest.size() && nest[cur_ir]) {
        const V stop = p == pred::IUGE ? over : s.m.cmp(cur, pred::IUGE, next, lim);
        stopped_out[cur_ir] = s.m.select(cur, stop, one, *stopped_in[cur_ir]);
    }
    return over;
}

// Loops whose back edges have no test, and for each the block that leaves it
// every round has to pass: the limit then takes a lane out there, as the
// loop's own end would. Leaving from the back edge takes a return from inside
// the loop: a discard in pixel programs, which turns early depth off, and
// where the lanes share group memory a way past the group's meetings. The
// lanes of a wave that came by different ways then need not be together again
// at a meeting behind the loop, and NVIDIA cards let the first of them through
// it: neighbours read what an earlier group left in the slots the others had
// still to write (bars of light on shaded water, CS_Classification_Water).
//
// A lane stopped in a loop inside another is to end, not to start the loop
// again with every round of the one around it. With shared group memory the
// loops around end for it too, by their own ways out (`nest`); else it keeps
// the return.
void Lower::find_limit_ways() {
    const bool shares = !s.pixel && s.lds_dwords > 0;
    if (!(s.pixel || s.mesh || shares) || counters.empty()) return;
    const Program& p = x.p;
    const size_t n = p.blocks.size();
    const auto order = ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(n, SIZE_MAX);
    for (size_t k = 0; k < order.size(); ++k) index[order[k]] = k;
    const auto idom = ir::idoms(p.blocks, order, index);
    const auto dominates = [&](size_t a, size_t b) {
        while (b != a && idom[b] != b && idom[b] != SIZE_MAX) b = idom[b];
        return b == a;
    };
    struct Loop {
        size_t header;
        std::vector<bool> blocks;
        std::vector<size_t> latches;
    };
    std::vector<Loop> loops;
    for (const size_t h : order) {
        Loop l{h, std::vector<bool>(n, false), {}};
        for (const size_t q : p.blocks[h].preds)
            if (index[q] != SIZE_MAX && index[h] <= index[q]) l.latches.push_back(q);
        if (l.latches.empty()) continue;
        l.blocks[h] = true;
        std::vector<size_t> stack = l.latches;
        while (!stack.empty()) {
            const size_t b = stack.back();
            stack.pop_back();
            if (l.blocks[b] || index[b] == SIZE_MAX) continue;
            l.blocks[b] = true;
            stack.insert(stack.end(), p.blocks[b].preds.begin(), p.blocks[b].preds.end());
        }
        loops.push_back(std::move(l));
    }
    // Whether the loop's back edges have no test of their own.
    const auto untested = [&](const Loop& l) {
        return std::all_of(l.latches.begin(), l.latches.end(), [&](size_t q) { return x.st.exits[q].kind == ExitKind::Jump; });
    };
    // The loop's way out, not one of those `taken` already.
    const auto way_out = [&](const Loop& l, const std::unordered_map<size_t, Leave>& taken) -> std::optional<size_t> {
        for (const size_t b : order) {
            if (!l.blocks[b] || taken.contains(b) || is_wide(x.st, b) || (b < ways.size() && ways[b])) continue;
            const structure::LaneExit& e = x.st.exits[b];
            if (e.kind != ExitKind::Branch || l.blocks[e.taken] == l.blocks[e.not_taken]) continue;
            if (!std::all_of(l.latches.begin(), l.latches.end(), [&](size_t q) { return dominates(b, q); })) continue;
            return b;
        }
        return std::nullopt;
    };
    const auto leave = [&](const Loop& l, size_t b) {
        const structure::LaneExit& e = x.st.exits[b];
        return Leave{l.header, l.blocks[e.taken] ? e.not_taken : e.taken, counters.contains(l.header) && untested(l)};
    };
    for (const Loop& l : loops) {
        if (!counters.contains(l.header)) continue;
        // (a header's loops come outermost first)
        std::vector<const Loop*> around;
        for (const Loop& o : loops)
            if (o.header != l.header && o.blocks[l.header]) around.push_back(&o);
        if (around.empty()) {
            if (!untested(l)) continue;
            if (const auto b = way_out(l, limit_ways)) limit_ways[*b] = leave(l, *b);
            continue;
        }
        if (!shares) {
            if (untested(l)) notes().nested_guard = true;
            continue;
        }
        // Every loop of the nest needs a way out, or none is changed.
        auto found = limit_ways;
        around.push_back(&l);
        bool all = true;
        for (const Loop* o : around) {
            if (std::any_of(found.begin(), found.end(), [&](const auto& f) { return f.second.header == o->header; })) continue;
            const auto b = way_out(*o, found);
            if (!b) {
                all = false;
                break;
            }
            found[*b] = leave(*o, *b);
        }
        if (!all) {
            if (untested(l)) notes().nested_guard = true;
            continue;
        }
        limit_ways = std::move(found);
        nest.resize(n, false);
        for (const Loop* o : around)
            for (size_t b = 0; b < n; ++b)
                if (o->blocks[b]) nest[b] = true;
    }
    stopped_in.resize(n);
    stopped_out.resize(n);
}

// The block a lane stopped by LOOP_LIMIT leaves through.
size_t Lower::abort_block() {
    if (abort) return *abort;
    notes().guarded_loop = true;
    const size_t a = s.m.new_block();
    if (s.pixel) {
        const V t = s.m.bool_(true);
        s.op(a, "discard", Attr::NoUnwind, s.t.void_, 82, {t});
    }
    s.m.terminate(a, Term::ret());
    abort = a;
    return a;
}

// The DXIL block a branch from IR block `from` to `to` goes to.
size_t Lower::edge(size_t from, size_t to) {
    const size_t target = block_[to].value();
    size_t preds = 0;
    for (size_t q : x.p.blocks[to].preds)
        if (block_[q]) ++preds;
    // Back edges stay as they are: the exiting block is the latch.
    if (preds < 2 || rpo[to] <= rpo[from]) return target;
    const size_t e = s.m.new_block();
    s.m.terminate(e, Term::br(target));
    edges[{from, to}] = e;
    return e;
}

// The incoming edges (phi, predecessor index) over which a join's value can
// reach a read. A join that only another read join consumes is read too
// (else a value with no DXIL form reaching a read through two joins would
// become zero), but only over edges a lane can take on its way there: each
// step back adds the branch a lane took on that edge, and a contradiction (a
// lane that skipped an arm is not one that ran it) leaves the edge dead. A
// back edge forgets the branches (the loop redefines their conditions); so
// does a loop's exit, taken at the iteration limit too. A branch the whole
// wave takes together (`wide`), and the way out a wave with no lane left
// takes behind a branch a stripped form left out (exit), say nothing of the
// lane's own condition. Fewer conditions are weaker, so keeping only the
// last few stays sound. (Between a join and the edge into the join that
// reads it, a lane crosses no back edge of a loop holding the first join,
// whose value dominates that edge, so a condition names the same values on
// both edges; the control flow is reducible.) An edge the program's own
// rules name for the join's register (by_hash Unread) is dead.
//
// The walk, with two lookups made cheap: whether a
// join was already walked with fewer conditions (by the subsets of the
// conditions, not by every set kept), and Bools::meet by condition set,
// remembered for the whole lowering (the table does not change).
SiteSet Lower::live_edges() const {
    constexpr size_t MAX_KNOWN = 4;
    const Program& p = x.p;
    const Structured& st = x.st;
    std::vector<std::pair<Value, std::vector<std::pair<Bool, bool>>>> work;
    work.reserve(read_phis.size());
    for (const Value v : read_phis) work.emplace_back(v, std::vector<std::pair<Bool, bool>>{});
    SiteSet live;
    std::unordered_map<Value, Walked> seen;
    while (!work.empty()) {
        auto [v, known] = std::move(work.back());
        work.pop_back();
        const auto at = phi_at.find(v);
        if (at == phi_at.end()) continue;
        const auto [b, i] = at->second;
        Walked& done = seen[v];
        // Known of fewer lanes than before: nothing new is live.
        std::vector<uint64_t> known_set = condition_set(known);
        if (done.covers(known_set)) continue;
        done.sets.insert(std::move(known_set));
        const auto& blk = p.blocks[b];
        for (size_t n = 0; n < blk.preds.size(); ++n) {
            const size_t q = blk.preds[n];
            if (!tail[q]) continue;
            const size_t join = blk.offset, from = p.blocks[q].offset;
            const Reg reg = blk.phis[i].reg;
            bool unread = false;
            for (const auto& u : rules.unread)
                if (u.join == join && u.from == from && std::find(u.regs.begin(), u.regs.end(), reg) != u.regs.end()) {
                    unread = true;
                    break;
                }
            if (unread) continue;
            std::vector<std::pair<Bool, bool>> k;
            const bool way = q < ways.size() && ways[q] && ways[q]->to == b;
            // Forward edges out of a block that is no loop's latch.
            const structure::LaneExit& ex = st.exits[q];
            if (ex.kind == ExitKind::Branch && ex.taken != ex.not_taken && rpo[ex.taken] > rpo[q] &&
                rpo[ex.not_taken] > rpo[q] && !is_wide(st, q) && !way && !limit_ways.contains(q)) {
                k = known;
                k.emplace_back(ex.when, ex.taken == b);
                if (k.size() > MAX_KNOWN) k.erase(k.begin(), k.end() - ptrdiff_t(MAX_KNOWN));
                std::vector<uint64_t> key = condition_set(k);
                auto memo = meet_memo.find(key);
                if (memo == meet_memo.end()) memo = meet_memo.emplace(std::move(key), st.bools.meet(k)).first;
                if (!memo->second) continue;
            } else if (rpo[q] < rpo[b]) {
                k = known;
            }
            live.insert({size_t(v), n});
            const Value arg = blk.phis[i].args[n];
            if (phi_at.contains(arg)) work.emplace_back(arg, std::move(k));
        }
    }
    return live;
}

void Lower::fill_phis() {
    // What an edge brings to a join of one kind may ask for a join of another
    // (a mask joined with numbers comes as its ballot, which asks for the
    // mask's own join), so rounds until none is left without its edges.
    std::vector<std::tuple<Value, size_t, Why>> zeroed;
    std::optional<size_t> marked;
    for (;;) {
        fill_round(zeroed, marked);
        if (pending_masks.empty() && made_phis.empty() && data_phis.empty() && free_phis.empty()) break;
    }
    // A join first read while the joins were filled (a mask's ballot, an SCC
    // test): an edge taken for dead may be live.
    if (marked && *marked != read_phis.size()) {
        const SiteSet live = live_edges();
        std::vector<std::pair<Value, Why>> found;
        for (const auto& [v, n, why] : zeroed)
            if (live.contains({size_t(v), n})) found.emplace_back(v, why);
        if (!found.empty()) throw Stop::retry(found);
    }
    auto taken = std::move(counters);
    counters.clear();
    for (auto& [header, c] : taken) s.m.set_phi(c.first, std::move(c.second));
    for (const auto& [v, b] : std::exchange(stop_phis, {})) {
        std::vector<std::pair<V, size_t>> incoming;
        for (const size_t q : x.p.blocks[b].preds) {
            if (!tail[q]) continue;
            const auto e = edges.find({q, b});
            incoming.emplace_back(nest[q] ? *stopped_out[q] : s.m.i32(0), e != edges.end() ? e->second : *tail[q]);
        }
        s.m.set_phi(v, std::move(incoming));
    }
}

// One round of fill_phis: the joins made so far get their edges. `zeroed`
// gathers the edges taken for dead (join, edge, what the value lacked),
// `marked` the number of read joins when the first round judged them.
void Lower::fill_round(std::vector<std::tuple<Value, size_t, Why>>& zeroed, std::optional<size_t>& marked) {
    const Program& p = x.p;
    // Lane-mask joins first (what an edge brings may ask for more joins, of
    // masks and of numbers): each edge's mask as the structure tracked it, a
    // constant or a scalar-built one included.
    const Structured& st = x.st;
    while (!pending_masks.empty()) {
        const auto [v, b, i] = pending_masks.back();
        pending_masks.pop_back();
        const auto& phi = p.blocks[b].phis[i];
        const size_t offset = p.blocks[b].offset;
        const std::vector<Bool>* args = nullptr;
        for (const auto& [value, masks] : st.phi_masks)
            if (value == phi.value) {
                args = &masks;
                break;
            }
        if (!args) throw unsupported(offset, "a lane-mask join of an untracked mask");
        std::vector<std::pair<V, size_t>> incoming;
        for (size_t n = 0; n < p.blocks[b].preds.size(); ++n) {
            const size_t q = p.blocks[b].preds[n];
            if (!tail[q]) continue;
            size_t qb = *tail[q];
            if (const auto e = edges.find({q, b}); e != edges.end()) qb = e->second;
            V xv;
            try {
                xv = boolean((*args)[n], qb);
            } catch (const Refused& r) {
                throw unsupported(offset, r.why);
            }
            // EXEC as a region hands it on behind a branch a stripped form left
            // out: without the lanes that were out of EXEC at the branch (it
            // holds none of them on the console, settle_left; here such a lane
            // may have come by a way the mask's path conditions do not describe).
            if (is_s_reg(phi.reg) && (ir::number(phi.reg) == EXEC || ir::number(phi.reg) == EXEC + 1) && inner[q] &&
                !left[*inner[q]].region[b]) {
                std::optional<Gone> g;
                try {
                    g = gone(q);
                } catch (const Refused& r) {
                    throw unsupported(offset, r.why);
                }
                if (g) xv = s.m.bin(qb, Bin::And, xv, g->stays);
            }
            incoming.emplace_back(xv, qb);
        }
        s.m.set_phi(v, std::move(incoming));
    }
    for (const auto& [m, b, i] : std::exchange(made_phis, {})) {
        const auto& phi = p.blocks[b].phis[i];
        std::vector<std::pair<V, size_t>> incoming;
        for (size_t n = 0; n < p.blocks[b].preds.size(); ++n) {
            const size_t q = p.blocks[b].preds[n];
            if (!tail[q]) continue;
            size_t qb = *tail[q];
            if (const auto e = edges.find({q, b}); e != edges.end()) qb = e->second;
            const auto mv = made.find(phi.args[n]);
            if (mv == made.end())
                throw unsupported(p.blocks[b].offset, "a join of values made of scalars without a number");
            incoming.emplace_back(mv->second, qb);
        }
        s.m.set_phi(m, std::move(incoming));
    }
    // The edges over which a join is read (live_edges); what the others bring
    // is never read.
    const SiteSet live = live_edges();
    if (!marked) marked = read_phis.size();
    // The joins that cannot be made of what their edges bring: all of them are
    // named at once, so the program is lowered anew once and not once for each.
    // (What a mask or SCC brings is asked for only while there is none: that
    // may name branches for a wave-wide form.)
    std::vector<std::pair<Value, Why>> failed;
    for (const auto& [v, b, i] : std::exchange(data_phis, {})) {
        const auto& phi = p.blocks[b].phis[i];
        const bool bit = phi.reg == ir::kScc;
        // A join of numbers with dead registers (`dead`): the paths that bring
        // those never read the result, so they bring zero. Not for a join that
        // is itself a lane mask (a ballot gives that one as data).
        bool numbers = !bit && !ix.masks.contains(phi.value) && !ix.highs.contains(phi.value);
        if (numbers) {
            numbers = false;
            for (const Value a : phi.args) {
                const auto it = vals.find(a);
                if (it != vals.end() && it->second.kind == Val::I32) {
                    numbers = true;
                    break;
                }
            }
        }
        std::vector<std::pair<V, size_t>> incoming;
        bool fails = false;
        for (size_t n = 0; n < p.blocks[b].preds.size() && !fails; ++n) {
            const size_t q = p.blocks[b].preds[n];
            if (!tail[q]) continue;
            size_t qb = *tail[q];
            if (const auto e = edges.find({q, b}); e != edges.end()) qb = e->second;
            const Value arg = phi.args[n];
            const auto fail = [&](Why why) {
                failed.emplace_back(phi.value, why);
                fails = true;
            };
            const bool read = live.contains({size_t(phi.value), n});
            if (read && !vals.contains(arg)) {
                (void)lazy_barycentric(arg);
                // A root parameter nothing read before the join (user data is
                // loaded on first use, in the entry block).
                if (!vals.contains(arg)) {
                    if (const auto pa = params.find(arg); pa != params.end()) {
                        const auto [param, dword] = pa->second;
                        const Val val = user(param, dword);
                        vals[arg] = val;
                    }
                }
            }
            std::optional<Val> val;
            if (const auto it = vals.find(arg); it != vals.end()) val = it->second;
            const bool missing_or_none = !val || val->kind == Val::Missing;
            V xv;
            if (val && ((val->kind == Val::I32 && !bit) || (val->kind == Val::Bit && bit))) {
                xv = val->v;
            } else if (missing_or_none && !bit && numbers && [&] {
                           std::vector<Value> seen_;
                           return dead(arg, seen_);
                       }()) {
                xv = s.m.i32(0);
            } else if (missing_or_none && !bit && read && mask_data == MaskData::Console &&
                       (ix.masks.contains(arg) || ix.highs.contains(arg))) {
                // A lane mask joined with numbers (a traversal that keeps its
                // lanes' masks on a stack with its node numbers): the mask comes
                // as the number it is, the ballot of its lanes where it is written.
                if (!failed.empty()) break;
                try {
                    xv = mask_dword(arg);
                } catch (const Refused& r) {
                    throw Stop::retry(phi.value, r.why);
                }
            } else if (missing_or_none && bit && read && mask_data == MaskData::Console && ix.scc_some.contains(arg)) {
                // SCC of a mask operation ("some lane is left") joined with a
                // scalar test: the compiler branches around code that sets SCC
                // and tests SCC after it, the skip bringing "no lane" along. As
                // data it is "some lane of the wave has the bit" - right only if
                // the wave took that skip together, as the console does: a lane
                // that skipped alone would bring "some lane" where the console
                // has the skipped code's SCC. So the branch must be one the wave
                // takes together; else its region is named for emit's retry to
                // widen it.
                if (!failed.empty()) break;
                bool per_lane = false;
                if (!is_wide(st, q) && st.exits[q].kind == ExitKind::Branch) {
                    for (const Atom& a : st.bools.support(st.exits[q].when))
                        if (a.kind != AtomKind::Uniform) {
                            per_lane = true;
                            break;
                        }
                }
                if (per_lane) {
                    for (size_t other : p.blocks[b].preds)
                        if (other != q) need(other);
                    throw Stop::retry(phi.value, LANE_MASK);
                }
                try {
                    xv = scc_some(arg);
                } catch (const Refused& r) {
                    throw Stop::retry(phi.value, r.why);
                }
            } else if (val && val->kind == Val::Bit && !bit && read) {
                fail("an SCC joined with SGPR values");
            } else if (val && val->kind == Val::Missing && read) {
                fail(val->why);
            } else if (read) {
                fail("a join of mismatched values");
            } else {
                Why why;
                if (val && val->kind == Val::Missing) why = val->why;
                else if (val && val->kind == Val::Bit && !bit) why = "an SCC joined with SGPR values";
                else why = "a join of mismatched values";
                zeroed.emplace_back(phi.value, n, why);
                xv = bit ? s.m.bool_(false) : s.m.i32(0);
            }
            if (!fails) incoming.emplace_back(xv, qb);
        }
        if (failed.empty()) s.m.set_phi(v, std::move(incoming));
    }
    if (!failed.empty()) throw Stop::retry(failed);
    for (const auto& [v, b, i] : std::exchange(free_phis, {})) {
        const auto& phi = p.blocks[b].phis[i];
        std::vector<std::pair<V, size_t>> incoming;
        for (size_t n = 0; n < p.blocks[b].preds.size(); ++n) {
            const size_t q = p.blocks[b].preds[n];
            if (!tail[q]) continue;
            size_t qb = *tail[q];
            if (const auto e = edges.find({q, b}); e != edges.end()) qb = e->second;
            const auto fv = free_.find(phi.args[n]);
            if (fv == free_.end())
                throw unsupported(p.blocks[b].offset, "a join of values made of scalars that did not lower");
            incoming.emplace_back(fv->second, qb);
        }
        s.m.set_phi(v, std::move(incoming));
    }
}

}  // namespace vicious::shader::emit
