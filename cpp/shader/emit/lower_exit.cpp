// The lowering's block ends and joins: branches, loop counts and their
// limit, critical-edge blocks, the edges over which a join is read, and the
// joins' incoming values (see lower.h).
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "shader/emit/lower.h"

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
        if (counters.contains(t) && rpo[t] <= rpo[b]) {
            const V ok = count_iteration(t, pred::IULT);
            const size_t abort_ = abort_block();
            term = Term::cond_br(ok, block_[t].value(), abort_);
        } else {
            enter_loop(b, t, cur);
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
        // Critical edges get a block of their own, so loops have dedicated
        // exits and preheaders as DXC emits them.
        const size_t t = edge(b, taken);
        const size_t f = edge(b, not_taken);
        for (const auto& [to, via] : {std::pair{taken, t}, std::pair{not_taken, f}}) {
            if (!back(to)) {
                // From an edge block, or from here.
                const size_t from = block_[to] == std::optional<size_t>{via} ? cur : via;
                enter_loop(b, to, from);
            }
        }
        term = Term::cond_br(cond, t, f);
        break;
    }
    case ExitKind::End:
        if (s.pixel && !exported[b] && !has_done_export(b)) {
            // A lane leaving without its final export was killed.
            const V t = s.m.bool_(true);
            s.op(cur, "discard", Attr::NoUnwind, s.t.void_, 82, {t});
        }
        term = Term::ret();
        break;
    case ExitKind::Indirect:
        throw unsupported(offset, "an indirect jump");
    }
    if (loop_report()) {
        // (a back edge with the loop report ends in a later block: `count_iteration`)
        tail[b] = cur;
    }
    s.m.terminate(cur, term);
}

// A forward edge into loop header `to` (from DXIL block `via`) starts its
// count at 0.
void Lower::enter_loop(size_t /*from*/, size_t to, size_t via) {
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
    // got yet, say), and the loop report names it. A million iterations a
    // pixel once hung the GPU for seconds a draw until Windows reset it
    // (PS_Textured_Eight).
    // With VICIOUS_SHADER_LOOP_CAPS=1 a pixel loop past 128 iterations, a
    // vertex or mesh loop past 256 or a compute loop past 4,096 is cut short
    // instead, real work included. (Raised from 1,024, 4,096 and 65,536, the
    // opening cutscene lost the card 14-25 frames in, in a minimap or shadow
    // mesh draw, while shaders read data that was not there yet.)
    uint32_t limit = loop_limit();
    if (limit == LOOP_LIMIT && loop_caps()) {
        if (s.pixel) limit = 1u << 7;
        else if (s.mesh || !s.threads) limit = 1u << 8;
        else limit = 1u << 12;
    }
    const V lim = s.m.i32(limit);
    const V over = s.m.cmp(c, p, next, lim);
    if (loop_report()) {
        // The loop report: the lanes the limit stops here say which program
        // and loop, in a block only they run. The back edge then leaves from
        // the block after it (`cur`).
        const V stop = p == pred::IUGE ? over : s.m.cmp(c, pred::IUGE, next, lim);
        const auto at = begin_guarded(stop);
        const uint32_t offset = uint32_t(x.p.blocks[to].offset);
        s.report_loop(cur, by_hash::current_hash(), offset);
        end_guarded(at, {});
    }
    counters.at(to).second.emplace_back(next, cur);
    return over;
}

// The block a lane stopped by LOOP_LIMIT leaves through.
size_t Lower::abort_block() {
    if (abort) return *abort;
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
                rpo[ex.not_taken] > rpo[q] && !is_wide(st, q) && !way) {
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
        for (const auto& [v, n, why] : zeroed)
            if (live.contains({size_t(v), n})) throw Stop::retry(v, why);
    }
    auto taken = std::move(counters);
    counters.clear();
    for (auto& [header, c] : taken) s.m.set_phi(c.first, std::move(c.second));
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
        for (size_t n = 0; n < p.blocks[b].preds.size(); ++n) {
            const size_t q = p.blocks[b].preds[n];
            if (!tail[q]) continue;
            size_t qb = *tail[q];
            if (const auto e = edges.find({q, b}); e != edges.end()) qb = e->second;
            const Value arg = phi.args[n];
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
                throw Stop::retry(phi.value, "an SCC joined with SGPR values");
            } else if (val && val->kind == Val::Missing && read) {
                throw Stop::retry(phi.value, val->why);
            } else if (read) {
                throw Stop::retry(phi.value, "a join of mismatched values");
            } else {
                Why why;
                if (val && val->kind == Val::Missing) why = val->why;
                else if (val && val->kind == Val::Bit && !bit) why = "an SCC joined with SGPR values";
                else why = "a join of mismatched values";
                zeroed.emplace_back(phi.value, n, why);
                xv = bit ? s.m.bool_(false) : s.m.i32(0);
            }
            incoming.emplace_back(xv, qb);
        }
        s.m.set_phi(v, std::move(incoming));
    }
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
