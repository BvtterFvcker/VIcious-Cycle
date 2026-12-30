// The lowering's lane booleans, console lanes, half-wave exchange, guards and
// branches left out (see lower.h).
#include <algorithm>

#include "shader/emit/lower.h"
#include "shader/emit/notes.h"

namespace vicious::shader::emit {

V Lower::boolean(Bool b, size_t at) {
    bool wrong = false;
    const auto r = reordered.import(x.st.bools, b, wrong);
    if (r && wrong) throw ir::Panic{"a lane boolean reordered for lowering is another function"};
    if (r) return lowered(*r, true, at);
    return lowered(b, false, at);
}

V Lower::lowered(Bool b, bool is_reordered, size_t at) {
    if (b == structure::kTrue || b == structure::kFalse) return s.m.bool_(b == structure::kTrue);
    if (const auto it = bools.find({at, is_reordered, b}); it != bools.end()) return it->second;
    Atom a_;
    Bool lo, hi;
    const bool found = is_reordered ? reordered.table().node(b, a_, lo, hi) : x.st.bools.node(b, a_, lo, hi);
    if (!found) throw ir::Panic{"not a constant"};
    const V a = atom(a_, at);
    V v;
    if (lo == structure::kFalse && hi == structure::kTrue) {
        v = a;
    } else if (lo == structure::kTrue && hi == structure::kFalse) {
        const V t = s.m.bool_(true);
        v = s.m.bin(at, Bin::Xor, a, t);
    } else if (lo == structure::kFalse) {
        const V h = lowered(hi, is_reordered, at);
        v = s.m.bin(at, Bin::And, a, h);
    } else if (hi == structure::kTrue) {
        const V l = lowered(lo, is_reordered, at);
        v = s.m.bin(at, Bin::Or, a, l);
    } else {
        const V l = lowered(lo, is_reordered, at);
        const V h = lowered(hi, is_reordered, at);
        v = s.m.select(at, a, h, l);
    }
    bools[{at, is_reordered, b}] = v;
    return v;
}

V Lower::atom(const Atom& a, size_t at) {
    switch (a.kind) {
    case AtomKind::Lane: {
        if (const auto it = lane_bits.find(a.a); it != lane_bits.end()) return it->second;
        const auto f = lane_fail.find(a.a);
        throw Refused{f != lane_fail.end() ? f->second : "a lane mask from a carry"};
    }
    case AtomKind::Uniform: {
        const Val g = get(a.a);
        if (g.kind == Val::Bit) return g.v;
        if (g.kind == Val::I32) {
            const V z = s.m.i32(0);
            return s.m.cmp(at, pred::NE, g.v, z);
        }
        throw Refused{g.why};
    }
    case AtomKind::Phi: {
        if (const auto it = mask_phis.find(a.a); it != mask_phis.end()) return it->second;
        const auto pa = phi_at.find(a.a);
        if (pa == phi_at.end()) throw Refused{"a lane-mask join without a phi"};
        const auto [b, i] = pa->second;
        if (!block_[b]) throw Refused{"an unreachable join"};
        const V v = s.m.phi(*block_[b], s.t.i1);
        mask_phis[a.a] = v;
        pending_masks.emplace_back(v, b, i);
        return v;
    }
    case AtomKind::Quad: return s.m.bool_(true);
    case AtomKind::QuadLive: return quad_live(a.a);
    case AtomKind::Opaque: {
        if (!console_lanes) throw Refused{"an opaque lane mask"};
        auto word = [&](Value v) {
            const Val g = get(v);
            if (g.kind != Val::I32) throw Refused{"an opaque lane mask"};
            return g.v;
        };
        const V lo = word(a.a);
        std::optional<V> hi;
        if (x.native.wave64) hi = word(a.b);
        return lane_bit(at, lo, hi);
    }
    case AtomKind::Constant: {
        if (!console_lanes) throw Refused{"a constant lane mask"};
        const V lo = s.m.i32(uint32_t(a.c));
        const V hi = s.m.i32(uint32_t(a.c >> 32));
        return lane_bit(at, lo, hi);
    }
    }
    throw Refused{"an opaque lane mask"};
}

std::optional<V> Lower::wave_base() {
    if (!halves) return std::nullopt;
    const uint32_t slot = *halves;
    if (wave_base_) return wave_base_;
    const size_t e = s.entry;
    const Ty i32t = s.t.i32;
    const V lds_ = s.lds();
    const V k = s.m.i32(slot);
    V ptr = s.m.element(e, lds_, k);
    const V zero = s.m.i32(0);
    s.m.store(e, ptr, zero);
    group_sync(e);
    const V lane = s.op(e, "waveGetLaneIndex", Attr::ReadOnly, i32t, 111, {});
    const V first = s.m.cmp(e, pred::EQ, lane, zero);
    const V k32 = s.m.i32(32);
    const V add = s.m.select(e, first, k32, zero);
    ptr = s.m.element(e, lds_, k);
    const V old = s.m.atomic(e, Rmw::Add, ptr, add);
    const V base = s.op(e, "waveReadLaneFirst.i32", Attr::NoUnwind, i32t, 118, {old});
    s.flags |= flags::WAVE_OPS;
    wave_base_ = base;
    return base;
}

V Lower::console_thread() {
    const size_t e = s.entry;
    const Ty i32t = s.t.i32;
    const V lane = s.op(e, "waveGetLaneIndex", Attr::ReadOnly, i32t, 111, {});
    if (const auto base = wave_base()) return s.m.bin(e, Bin::Add, *base, lane);
    const V flat = s.op(e, "flattenedThreadIdInGroup.i32", Attr::ReadNone, i32t, 96, {});
    const V first = s.op(e, "waveReadLaneFirst.i32", Attr::NoUnwind, i32t, 118, {flat});
    const uint32_t w = s.wave_size.value_or(32);
    const V mask = s.m.i32(~(w - 1));
    const V base = s.m.bin(e, Bin::And, first, mask);
    return s.m.bin(e, Bin::Add, base, lane);
}

V Lower::console_lane() {
    if (!exchange) return lane_index();
    if (clane) return *clane;
    const size_t e = s.entry;
    const V f = console_thread();
    const V k63 = s.m.i32(63);
    const V cl = s.m.bin(e, Bin::And, f, k63);
    s.flags |= flags::WAVE_OPS;
    clane = cl;
    return cl;
}

V Lower::group_sync(size_t block) {
    meets.push_back(ir_block(block));
    const V mode = s.m.i32(MEETING_MODE);
    const Ty void_ = s.t.void_;
    return s.op(block, "barrier", Attr::NoDuplicate, void_, 80, {mode});
}

// Each thread clears its part of the group memory the program declares.
void Lower::clear_group_memory() {
    const auto* cs = std::get_if<native::ComputeIo>(&x.native.io);
    const uint32_t threads = cs ? cs->threads[0] * cs->threads[1] * cs->threads[2] : 0;
    const uint32_t dwords = cs ? cs->lds_bytes() / 4 : 0;
    if (threads == 0 || dwords % threads != 0) throw unsupported(0, "group memory cleared in uneven parts");
    const V thread = s.op(s.entry, "flattenedThreadIdInGroup.i32", Attr::ReadNone, s.t.i32, 96, {});
    const V lds_ = s.lds(), zero = s.m.i32(0);
    for (uint32_t at = 0; at < dwords; at += threads)
        s.m.store(s.entry, s.m.element(s.entry, lds_, s.m.bin(s.entry, Bin::Add, thread, s.m.i32(at))), zero);
    group_sync(s.entry);
}

size_t Lower::ir_block(size_t block) const {
    if (block == cur) return cur_ir;
    for (size_t b = 0; b < tail.size(); ++b)
        if (tail[b] == block || block_[b] == block) return b;
    return cur_ir;
}

// A first-lane read each half of the console wave answers for itself, noted
// (notes.h) unless it cannot differ: every lane holds the value, or the lanes
// then compare their own value with it (a loop that serves the lanes that hold
// one value at a time, which each half may do in its own order).
void Lower::half_first(const ir::Inst& in) {
    if (in.writes.empty()) return;
    if (x.native.stage != native::HwStage::Cs || !s.threads || (*s.threads)[0] * (*s.threads)[1] * (*s.threads)[2] <= 32)
        return;
    const auto& f = in.fields;
    if (f.list_len == 0 || !is_vector(f.list[0])) return;
    const Value src = in.read(ir::V(f.list[0].a)), got = in.writes[0].second;
    if (src == ir::kNone) return;
    for (const auto& b : x.p.blocks)
        for (const auto& i : b.insts) {
            if (!ir::starts(i.name, "v_cmp")) continue;
            bool own = false, first = false;
            for (const auto& [r, v] : i.reads) {
                own = own || v == src;
                first = first || v == got;
            }
            if (own && first) return;
        }
    if (!alike_noted) alike_noted = alike::find(x.p, x.st, x.res.waterfall.reads);
    if (alike_noted && alike_noted->holds(src, cur_ir)) return;
    notes().half_firsts.push_back(uint32_t(in.machine.offset));
}

// Whether a loop around the instruction being lowered is left on a scalar test
// made of `got`, a first-lane read of its own. Each half answering for itself,
// one with no lane in EXEC reads a number nothing wrote for it, and a loop that
// takes a bit off that number a round, until one is left, never ends there.
bool Lower::loop_ends_on(Value got) {
    if (!loops_) loops_ = alike::loops_of(x.p, x.st);
    for (const auto& lp : *loops_) {
        if (!lp.blocks[cur_ir]) continue;
        for (const size_t e : lp.exits) {
            const auto& insts = x.p.blocks[e].insts;
            if (insts.empty() || !ir::starts(insts.back().name, "s_cbranch_scc")) continue;
            std::vector<Value> work{insts.back().read(ir::kScc)}, seen;
            while (!work.empty()) {
                const Value v = work.back();
                work.pop_back();
                if (v == got) return true;
                const auto d = def_block.find(v);
                if (d == def_block.end() || !lp.blocks[d->second] || std::find(seen.begin(), seen.end(), v) != seen.end())
                    continue;
                seen.push_back(v);
                const auto& b = x.p.blocks[d->second];
                for (const auto& phi : b.phis)
                    if (phi.value == v) work.insert(work.end(), phi.args.begin(), phi.args.end());
                for (const auto& i : b.insts) {
                    if (!ir::starts(i.name, "s_") || ir::has(i.name, "load")) continue;
                    if (std::none_of(i.writes.begin(), i.writes.end(), [&](const auto& w) { return w.second == v; })) continue;
                    for (const auto& [r, from] : i.reads) work.push_back(from);
                }
            }
        }
    }
    return false;
}

std::vector<std::pair<V, V>> Lower::exchange_halves(size_t at, const std::vector<V>& mine) {
    std::vector<std::pair<V, V>> out(mine.size());
    if (!exchange || std::get<1>(*exchange)) {
        const V z = s.m.i32(0);
        for (size_t k = 0; k < mine.size(); ++k) out[k] = {mine[k], z};
        return out;
    }
    const uint32_t slot = std::get<0>(*exchange);
    if (local) {
        const V cl = console_lane();
        const V k32 = s.m.i32(32);
        const V z = s.m.i32(0);
        const V upper = s.m.cmp(at, pred::IUGE, cl, k32);
        for (size_t k = 0; k < mine.size(); ++k) {
            const V lo = s.m.select(at, upper, z, mine[k]);
            const V hi = s.m.select(at, upper, mine[k], z);
            out[k] = {lo, hi};
        }
        return out;
    }
    std::vector<size_t> rest;
    for (size_t k = 0; k < mine.size(); ++k) {
        const auto had = swapped_in.find({at, mine[k].packed()});
        if (s.m.alike_in_group(mine[k])) out[k] = {mine[k], mine[k]};
        else if (had != swapped_in.end()) out[k] = had->second;
        else rest.push_back(k);
    }
    notes().alike += uint32_t(mine.size() - rest.size());
    if (rest.empty()) return out;
    if (loop_tests.empty()) loop_tests = own_loop_tests(x.st).value_or(std::vector<bool>(x.p.blocks.size()));
    if (cur_ir < loop_tests.size() && loop_tests[cur_ir])
        notes().loop_swaps.push_back(uint32_t(x.p.blocks[cur_ir].insts[cur_inst].machine.offset));
    const V own = exchange_pair(slot);
    const V cl = console_lane();
    const V five = s.m.i32(5);
    const V half = s.m.bin(at, Bin::LShr, cl, five);
    const V lds_ = s.lds();
    for (size_t from = 0; from < rest.size(); from += swap_values) {
        const size_t to = std::min<size_t>(rest.size(), from + swap_values);
        // (Its place among the words: settle_swaps.)
        const V pr = s.m.bin(at, Bin::Add, own, s.m.i32(0));
        const V index = s.m.bin(at, Bin::Add, pr, half);
        const auto word = [&](V base, size_t k) {
            return s.m.element(at, lds_, k == 0 ? base : s.m.bin(at, Bin::Add, base, s.m.i32(uint32_t(k))));
        };
        for (size_t k = from; k < to; ++k) s.m.store(at, word(index, 2 * (k - from)), mine[rest[k]]);
        const V met = group_sync(at);
        for (size_t k = from; k < to; ++k) {
            const V lo = s.m.load(at, word(pr, 2 * (k - from)));
            const V hi = s.m.load(at, word(pr, 2 * (k - from) + 1));
            out[rest[k]] = {lo, hi};
            swapped_in[{at, mine[rest[k]].packed()}] = {lo, hi};
        }
        swaps.push_back({pr, met, group_sync(at)});
        notes().swapped += uint32_t(to - from);
        ++notes().swaps;
    }
    return out;
}

V Lower::exchange_pair(uint32_t slot) {
    if (pair) return *pair;
    const size_t e = s.entry;
    const V thread = console_thread();
    const V six = s.m.i32(6);
    const V w = s.m.bin(e, Bin::LShr, thread, six);
    const V words = s.m.bin(e, Bin::Mul, w, s.m.i32(2 * swap_places * swap_values));
    const V base = s.m.i32(slot);
    const V v = s.m.bin(e, Bin::Add, base, words);
    pair = v;
    return v;
}

V Lower::scc_some(Value scc) {
    const auto it = ix.scc_some.find(scc);
    if (it == ix.scc_some.end()) throw Refused{LANE_MASK};
    const Bool m = it->second;
    if (!console_lanes || local || (!exchange && halves)) throw Refused{LANE_MASK};
    std::optional<size_t> made_in;
    if (const auto d = def_block.find(scc); d != def_block.end()) made_in = d->second;
    size_t at;
    if (!made_in) at = s.entry;
    else if (*made_in == cur_ir) at = cur;
    else if (tail[*made_in]) at = *tail[*made_in];
    else throw Refused{"a lane mask written after its use"};
    const V bit = boolean(m, at);
    const Ty i1t = s.t.i1, i32t = s.t.i32;
    V some = s.op(at, "waveAnyTrue", Attr::NoUnwind, i1t, 113, {bit});
    s.flags |= flags::WAVE_OPS;
    if (!(exchange && !std::get<1>(*exchange))) return some;
    if (made_in && !all_lanes(*made_in)) {
        need(*made_in);
        throw Refused{"a lane mask exchanged where not every lane runs"};
    }
    some = s.m.cast(at, Cast::ZExt, some, i32t);
    const auto [lo, hi] = exchange_halves(at, some);
    const V both = s.m.bin(at, Bin::Or, lo, hi);
    const V z = s.m.i32(0);
    return s.m.cmp(at, pred::NE, both, z);
}

V Lower::wave_wide(size_t b, Bool when) {
    static constexpr Why WHY = "a wave-wide branch where not every lane runs";
    const auto any_ = wave_any_of(x.st, b);
    if (!any_) throw Refused{"a wave-wide branch on a scalar condition"};
    const bool any = *any_;
    if (!exchange && !halves && console_lanes && mask_data == MaskData::Console) {
        const size_t c = cur;
        const V mine = boolean(when, c);
        const Ty i1t = s.t.i1;
        s.flags |= flags::WAVE_OPS;
        return s.op(c, any ? "waveAnyTrue" : "waveAllTrue", Attr::NoUnwind, i1t, any ? 113 : 114, {mine});
    }
    if (local || !(exchange && !std::get<1>(*exchange))) throw Refused{WHY};
    if (!all_lanes(b)) {
        need(b);
        throw Refused{WHY};
    }
    const size_t c = cur;
    const V mine = boolean(when, c);
    V set = mine;
    if (!any) {
        const V t = s.m.bool_(true);
        set = s.m.bin(c, Bin::Xor, mine, t);
    }
    const Ty i1t = s.t.i1, i32t = s.t.i32;
    V some = s.op(c, "waveAnyTrue", Attr::NoUnwind, i1t, 113, {set});
    s.flags |= flags::WAVE_OPS;
    some = s.m.cast(c, Cast::ZExt, some, i32t);
    const auto [lo, hi] = exchange_halves(c, some);
    const size_t c2 = cur;
    const V both = s.m.bin(c2, Bin::Or, lo, hi);
    const V z = s.m.i32(0);
    return s.m.cmp(c2, any ? pred::NE : pred::EQ, both, z);
}

bool Lower::all_lanes(size_t b) const {
    if (!exchange) return true;
    const auto& all = std::get<2>(*exchange);
    return b < all.size() && all[b];
}

V Lower::lane_bit(size_t at, V lo, std::optional<V> hi) {
    s.flags |= flags::WAVE_OPS;
    V lane;
    if (exchange) {
        lane = console_lane();
    } else if (halves) {
        const V f = console_thread();
        const V k63 = s.m.i32(63);
        lane = s.m.bin(s.entry, Bin::And, f, k63);
    } else {
        lane = s.op(at, "waveGetLaneIndex", Attr::ReadOnly, s.t.i32, 111, {});
    }
    const V k31 = s.m.i32(31);
    const V k32 = s.m.i32(32);
    const V one = s.m.i32(1);
    const V z = s.m.i32(0);
    V word = lo;
    if (hi) {
        const V low = s.m.cmp(at, pred::IULT, lane, k32);
        word = s.m.select(at, low, lo, *hi);
    }
    const V sh = s.m.bin(at, Bin::And, lane, k31);
    V t = s.m.bin(at, Bin::LShr, word, sh);
    t = s.m.bin(at, Bin::And, t, one);
    return s.m.cmp(at, pred::NE, t, z);
}

std::optional<V> Lower::guard(size_t b, size_t i) {
    if (unguarded) return std::nullopt;
    std::optional<V> g;
    if (const auto gb = guard_of(x.st, b, i)) g = boolean(*gb, cur);
    const auto gn = gone(b);
    if (!gn) return g;
    const V stays = gn->stays;
    if (!g) return stays;
    if (const auto it = live_guards.find({cur, *g}); it != live_guards.end()) return it->second;
    const V both = s.m.bin(cur, Bin::And, *g, stays);
    live_guards[{cur, *g}] = both;
    return both;
}

std::optional<Gone> Lower::gone(size_t b) {
    if (b >= inner.size() || !inner[b]) return std::nullopt;
    return gone_site(*inner[b]);
}

std::optional<Gone> Lower::gone_site(size_t k) {
    if (const auto it = gone_.find(k); it != gone_.end()) return it->second;
    const size_t site = left[k].block;
    const auto around = gone(site);
    if (!tail[site]) throw Refused{"a branch left out that is lowered after its region"};
    const size_t at = *tail[site];
    std::optional<Bool> left_mask;
    for (const auto& [blk, m] : x.st.left)
        if (blk == site) {
            left_mask = m;
            break;
        }
    if (!left_mask) throw Refused{"a branch left out without its lane mask"};
    V leaves = boolean(*left_mask, at);
    if (around) leaves = s.m.bin(at, Bin::Or, leaves, around->leaves);
    const V t = s.m.bool_(true);
    const V stays = s.m.bin(at, Bin::Xor, leaves, t);
    const Ty i1t = s.t.i1;
    V some = s.op(at, "waveAnyTrue", Attr::NoUnwind, i1t, 113, {stays});
    s.flags |= flags::WAVE_OPS;
    const bool whole = every && (*every)[site];
    const auto term_at = s.m.term(at);
    const bool ends = left[k].ends && whole && !s.pixel && term_at && term_at->kind == Term::Br;
    if (ask.contains(site) && gone_slot) {
        const uint32_t slot = *gone_slot;
        if (!whole) {
            need(site);
            throw Refused{"a branch left out before a meeting where not every lane runs"};
        }
        const uint32_t group = s.threads ? (*s.threads)[0] * (*s.threads)[1] * (*s.threads)[2] : 0;
        const bool console = group > 64 && group % 64 == 0 && (ends || wavewise.contains(site));
        if (!gone_own) {
            const size_t e = s.entry;
            const V thread = console_thread();
            const V five = s.m.i32(5);
            const V w = s.m.bin(e, Bin::LShr, thread, five);
            const V base = s.m.i32(slot);
            gone_own = s.m.bin(e, Bin::Add, base, w);
        }
        const V own = *gone_own;
        const Ty i32t = s.t.i32;
        const V lds_ = s.lds();
        const V mine = s.m.cast(at, Cast::ZExt, some, i32t);
        const V ptr = s.m.element(at, lds_, own);
        s.m.store(at, ptr, mine);
        group_sync(at);
        V all = s.m.i32(0);
        if (console) {
            const V base = s.m.i32(slot);
            const V w = s.m.bin(at, Bin::Sub, own, base);
            const V one = s.m.i32(1);
            V other = s.m.bin(at, Bin::Xor, w, one);
            other = s.m.bin(at, Bin::Add, base, other);
            for (const V kk : {own, other}) {
                const V p = s.m.element(at, lds_, kk);
                const V xv = s.m.load(at, p);
                all = s.m.bin(at, Bin::Or, all, xv);
            }
        } else {
            for (uint32_t w = 0; w < (group + 31) / 32; ++w) {
                const V kk = s.m.i32(slot + w);
                const V p = s.m.element(at, lds_, kk);
                const V xv = s.m.load(at, p);
                all = s.m.bin(at, Bin::Or, all, xv);
            }
        }
        group_sync(at);
        const V z = s.m.i32(0);
        some = s.m.cmp(at, pred::NE, all, z);
    }
    V g = s.m.bin(at, Bin::Xor, some, t);
    if (around && !around->ended) g = s.m.bin(at, Bin::Or, g, around->gone);
    const V live = s.m.bin(at, Bin::Xor, g, t);
    if (ends) {
        if (const auto tm = s.m.term(at); tm && tm->kind == Term::Br) {
            const size_t next = tm->t;
            const size_t end = s.m.new_block();
            s.m.terminate(end, Term::ret());
            s.m.terminate(at, Term::cond_br(g, end, next));
            const V f = s.m.bool_(false);
            const Gone r{f, t, leaves, stays, true};
            gone_[k] = r;
            return r;
        }
    }
    const Gone r{g, live, leaves, stays, false};
    gone_[k] = r;
    return r;
}

}  // namespace vicious::shader::emit
