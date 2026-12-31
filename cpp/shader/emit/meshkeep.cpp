// (Pack walks round fire and carries bones of many small bushes, all same bush, one after other: hunters 0 to 11 first bush,
// 12 to 23 second one. Which bush a hunter has is own number cut by how many bones one bush has. Where bush stands, how it
// bends in wind: same for all its bones, yet asked again in each round. So answer stays in hand: when hunter comes round with
// same bush as before, he doesn't ask again.
//
// What to keep in hand and what to work out again is weighed: a thing in hand costs six, a word from wall three, a look at
// painting thirty-two, a thought one. Cheapest cut between what is asked and what is wanted wins; under nine hundred spared
// nobody bothers.)
#include <algorithm>
#include <bit>
#include <iterator>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {

constexpr size_t NOWHERE = SIZE_MAX;
constexpr uint8_t DRAW = 0, COPY = 1, OWN = 2;
constexpr int64_t PRODUCT = 42, ROW = 59, TYPED = 68, WORDS = 139;
constexpr int64_t DISPATCH = 93, IN_GROUP = 95, NUMBER = 96, FIRST = 118;
constexpr uint32_t IN_HAND = 6, ENDLESS = UINT32_MAX / 4;
constexpr size_t MOST_HELD = 250, MOST_KEYS = 4;

// (Water runs from spring to lake through narrow places; where it runs full is cheapest cut.)
struct Flow {
    std::vector<size_t> first, next, to;
    std::vector<uint32_t> room;
    explicit Flow(size_t places) : first(places, NOWHERE) {}
    void one(size_t from, size_t into, uint32_t much) {
        next.push_back(first[from]);
        first[from] = to.size();
        to.push_back(into);
        room.push_back(much);
    }
    void join(size_t from, size_t into, uint32_t much) { one(from, into, much), one(into, from, 0); }
    std::vector<size_t> depths(size_t source) const {
        std::vector<size_t> depth(first.size(), NOWHERE), seen{source};
        depth[source] = 0;
        for (size_t k = 0; k < seen.size(); ++k)
            for (size_t e = first[seen[k]]; e != NOWHERE; e = next[e])
                if (room[e] > 0 && depth[to[e]] == NOWHERE) depth[to[e]] = depth[seen[k]] + 1, seen.push_back(to[e]);
        return depth;
    }
    // (Who still gets water once all is full; none where water never ends.)
    std::optional<std::vector<bool>> fill(size_t source, size_t sink) {
        uint64_t through = 0;
        for (;;) {
            const std::vector<size_t> depth = depths(source);
            if (depth[sink] == NOWHERE) {
                if (through >= ENDLESS) return std::nullopt;
                std::vector<bool> wet(depth.size());
                for (size_t k = 0; k < depth.size(); ++k) wet[k] = depth[k] != NOWHERE;
                return wet;
            }
            std::vector<size_t> ahead = first, path;
            for (;;) {
                const size_t here = path.empty() ? source : to[path.back()], e = ahead[here];
                if (here == sink) {
                    uint32_t most = ENDLESS;
                    for (const size_t x : path) most = std::min(most, room[x]);
                    for (const size_t x : path) room[x] -= most, room[x ^ 1] += most;
                    through += most;
                    if (through >= ENDLESS) return std::nullopt;
                    path.resize(size_t(std::find_if(path.begin(), path.end(), [&](size_t x) { return room[x] == 0; }) - path.begin()));
                } else if (e == NOWHERE) {
                    if (path.empty()) break;
                    const size_t x = path.back();
                    path.pop_back();
                    ahead[to[x ^ 1]] = next[x];
                } else if (room[e] > 0 && depth[to[e]] == depth[here] + 1) {
                    path.push_back(e);
                } else {
                    ahead[here] = next[e];
                }
            }
        }
    }
};

}  // namespace

struct MeshKeep {
    struct Round {
        size_t header;
        std::vector<bool> inside;
    };
    struct Part {
        size_t entry = 0, from = 0;
        std::vector<size_t> blocks;
        std::vector<bool> inside;
        uint32_t price = 0;
    };
    // (What each way brings along a stretch of trail: 0 nothing yet, 1 fresh, more: a meeting.)
    struct Reach {
        std::vector<size_t> at_end, joins;
    };

    Module& m;
    uint32_t least;
    Module::Analysis tree;
    std::vector<Effect> effects;
    std::vector<size_t> after, round, place;             // (where trails meet again; which small circle; which stone)
    std::vector<std::vector<size_t>> deciders, joined;   // (who sends you here; who decides which way you came)
    std::vector<bool> inside;
    std::vector<Round> inner;
    size_t before = 0, header = 0, latch = 0;
    std::vector<uint8_t> level;                          // (grunts, then stones)

    TypeDef::Kind kind(uint32_t i) const { return m.types_[m.insts_[i].ty.id].kind; }
    bool held(uint32_t i) const { return kind(i) == TypeDef::Int || kind(i) == TypeDef::Half || kind(i) == TypeDef::Float; }
    const Term* fork(size_t b) const {
        const auto& t = m.blocks_[b].term;
        return t && t->kind == Term::CondBr ? &*t : nullptr;
    }
    template <class F>
    void grunts(size_t b, F&& f) const {
        for (const uint32_t i : m.blocks_[b].phis) f(i);
        for (const uint32_t i : m.blocks_[b].body) f(i);
    }

    // (Pebbles lie beside basket they came from.)
    void pebbles_home() {
        const std::vector<size_t> order = m.in_order();
        const auto from = [&](uint32_t i) -> std::optional<uint32_t> {
            const Op& op = m.insts_[i].op;
            return op.kind == Op::Extract && op.a.kind == V::Inst ? std::optional(op.a.i) : std::nullopt;
        };
        std::unordered_map<uint32_t, std::vector<uint32_t>> fields;
        for (const size_t b : order)
            for (const uint32_t i : m.blocks_[b].body)
                if (const auto f = from(i)) fields[*f].push_back(i);
        for (const size_t b : order) {
            // (one that comes from a meeting stays on its stone's front)
            std::vector<uint32_t> body, next;
            const auto lay = [&](uint32_t start) {
                next.push_back(start);
                while (!next.empty()) {
                    const uint32_t i = next.back();
                    next.pop_back();
                    body.push_back(i);
                    if (const auto it = fields.find(i); it != fields.end())
                        next.insert(next.end(), it->second.rbegin(), it->second.rend());
                }
            };
            for (const uint32_t p : m.blocks_[b].phis)
                if (const auto it = fields.find(p); it != fields.end())
                    for (const uint32_t i : it->second) lay(i);
            for (const uint32_t i : m.blocks_[b].body)
                if (!from(i)) lay(i);
            m.blocks_[b].body = std::move(body);
        }
    }

    std::vector<size_t> deciding(size_t b) const {
        std::vector<bool> between(m.blocks_.size(), false);
        between[tree.idom[b]] = true;
        std::vector<size_t> work = tree.preds[b], out;
        while (!work.empty()) {
            const size_t x = work.back();
            work.pop_back();
            if (between[x]) continue;
            between[x] = true;
            work.insert(work.end(), tree.preds[x].begin(), tree.preds[x].end());
        }
        work = tree.preds[b];
        for (const size_t p : work)
            if (fork(p) && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
        while (!work.empty()) {
            const size_t x = work.back();
            work.pop_back();
            for (const size_t d : deciders[x])
                if (between[d] && std::find(out.begin(), out.end(), d) == out.end()) out.push_back(d), work.push_back(d);
        }
        return out;
    }

    Why shape() {
        tree = m.analyze();
        effects = m.effects();
        const size_t n = m.blocks_.size();
        std::vector<size_t> outputs, ends;
        for (const size_t b : tree.rpo) {
            if (std::any_of(m.blocks_[b].body.begin(), m.blocks_[b].body.end(), [&](uint32_t i) {
                    const auto c = m.shout_of(i);
                    return c == 169 || c == 171 || c == 172;
                }))
                outputs.push_back(b);
            if (successors(m.blocks_[b].term).len == 0) ends.push_back(b);
        }
        for (const size_t h : tree.rpo) {
            std::vector<size_t> work;
            for (const size_t p : tree.preds[h])
                if (tree.dominates(h, p)) work.push_back(p);
            if (work.empty()) continue;
            std::vector<bool> in(n, false);
            in[h] = true;
            while (!work.empty()) {
                const size_t b = work.back();
                work.pop_back();
                if (in[b]) continue;
                in[b] = true;
                work.insert(work.end(), tree.preds[b].begin(), tree.preds[b].end());
            }
            inner.push_back({h, std::move(in)});
        }
        const auto main = std::find_if(inner.begin(), inner.end(), [&](const Round& r) {
            return std::all_of(outputs.begin(), outputs.end(), [&](size_t b) { return r.inside[b]; });
        });
        if (main == inner.end() || outputs.empty() || ends.size() != 1) return "no single loop with every output";
        header = main->header;
        inside = main->inside;
        inner.erase(main);
        std::vector<size_t> back, ahead;
        for (const size_t p : tree.preds[header]) (inside[p] ? back : ahead).push_back(p);
        if (back.size() != 1 || ahead.size() != 1) return "no single loop with every output";
        latch = back[0];
        before = ahead[0];
        std::erase_if(inner, [&](const Round& r) { return !inside[r.header]; });
        std::vector<std::vector<size_t>> reverse(n);
        for (const size_t b : tree.rpo) reverse[b] = tree.preds[b];
        after = idoms(reverse, ends[0]);
        after[ends[0]] = NOWHERE;
        deciders.assign(n, {});
        for (const size_t b : tree.rpo) {
            const Term* t = fork(b);
            if (!t) continue;
            for (const size_t s : {t->t, t->f})
                for (size_t x = s; x != NOWHERE && x != after[b]; x = after[x])
                    if (std::find(deciders[x].begin(), deciders[x].end(), b) == deciders[x].end()) deciders[x].push_back(b);
        }
        round.assign(n, NOWHERE);
        for (size_t b = 0; b < n; ++b) {
            ptrdiff_t most = 0;
            for (size_t k = 0; k < inner.size(); ++k) {
                const ptrdiff_t size = std::count(inner[k].inside.begin(), inner[k].inside.end(), true);
                if (inner[k].inside[b] && size > most) most = size, round[b] = k;
            }
        }
        place.assign(m.insts_.size(), NOWHERE);
        joined.assign(n, {});
        for (const size_t b : tree.rpo) {
            grunts(b, [&](uint32_t i) { place[i] = b; });
            if (!m.blocks_[b].phis.empty() && b != 0) joined[b] = deciding(b);
        }
        return nullptr;
    }

    uint8_t of(V v) const { return v.kind == V::Inst ? level[v.i] : DRAW; }

    void levels(const std::unordered_set<uint32_t>& copies) {
        const size_t n = m.insts_.size(), blocks = m.blocks_.size();
        std::vector<bool> mixed(blocks, false);
        level.assign(n + blocks, DRAW);
        for (;;) {
            for (bool changed = true; changed;) {
                changed = false;
                for (const size_t b : tree.rpo)
                    grunts(b, [&](uint32_t i) {
                        const Op& op = m.insts_[i].op;
                        uint8_t most = DRAW;
                        for_each_operand(op, [&](V v) { most = std::max(most, of(v)); });
                        uint8_t now = most;
                        if (copies.contains(i)) now = COPY;
                        else if (mixed[b]) now = OWN;
                        else if (op.kind == Op::Phi) {
                            if (b == header) now = OWN;
                            else
                                for (const size_t d : joined[b])
                                    if (const Term* t = fork(d)) now = std::max(now, of(t->cond));
                        } else if (op.kind == Op::Load) {
                            if (!m.carved(op.a)) now = OWN;
                        } else if (op.kind == Op::Store || op.kind == Op::AtomicRmw || op.kind == Op::CmpXchg) {
                            now = OWN;
                        } else if (op.kind == Op::Call) {
                            const auto c = m.shout_of(i);
                            if (c == NUMBER || c == IN_GROUP || c == DISPATCH) now = OWN;
                            else if (c == FIRST) now = most == DRAW ? DRAW : OWN;
                            else if (effects[op.n] == Effect::Lanes || effects[op.n] == Effect::Writes) now = OWN;
                        }
                        if (now > level[i]) level[i] = now, changed = true;
                    });
            }
            std::vector<size_t> parted;
            for (const Round& r : inner) {
                if (mixed[r.header]) continue;
                bool own = false;
                for (size_t b = 0; b < blocks; ++b) {
                    if (!r.inside[b]) continue;
                    grunts(b, [&](uint32_t i) { own = own || level[i] == OWN; });
                    if (const Term* t = fork(b)) own = own || of(t->cond) == OWN;
                }
                if (!own) continue;
                for (size_t b = 0; b < blocks; ++b)
                    if (r.inside[b]) parted.push_back(b);
            }
            if (parted.empty()) break;
            for (const size_t b : parted) mixed[b] = true;
        }
        for (size_t b = 0; b < blocks; ++b)
            if (const Term* t = fork(b)) level[n + b] = of(t->cond);
    }

    bool one_more(uint32_t i, V than) const {
        const Op& op = m.insts_[i].op;
        if (op.kind != Op::Bin || Bin(op.code) != Bin::Add) return false;
        return (op.a == than && m.int_value(op.b) == 1) || (op.b == than && m.int_value(op.a) == 1);
    }

    // (Which bush: own number cut by how many bones a bush has, or beaten with one over that and looked at from above.)
    std::unordered_set<uint32_t> bushes() {
        levels({});
        std::vector<bool> number(m.insts_.size(), false);
        for (const size_t b : tree.rpo) {
            for (const uint32_t i : m.blocks_[b].phis) number[i] = b == header;
            for (const uint32_t i : m.blocks_[b].body) {
                const Op& op = m.insts_[i].op;
                const auto c = m.shout_of(i);
                const bool whole = op.kind == Op::Bin || op.kind == Op::Cmp || op.kind == Op::Select || op.kind == Op::Cast ||
                                   op.kind == Op::Extract || (op.kind == Op::Call && c && *c >= 6 && *c <= 56);
                bool own = false, other = false;
                for_each_operand(op, [&](V v) {
                    if (v.kind != V::Inst) return;
                    own = own || number[v.i];
                    other = other || (!number[v.i] && level[v.i] != DRAW);
                });
                number[i] = c == NUMBER || c == IN_GROUP || (whole && own && !other);
            }
        }
        const auto numbered = [&](V v) { return v.kind == V::Inst && number[v.i]; };
        const auto common = [&](V v) { return v.kind == V::Inst && level[v.i] == DRAW; };
        std::unordered_set<uint32_t> cut, below;
        for (const size_t b : tree.rpo) {
            if (!inside[b]) continue;
            for (const uint32_t i : m.blocks_[b].body) {
                const Op& op = m.insts_[i].op;
                bool found = false;
                if (op.kind == Op::Bin && Bin(op.code) == Bin::UDiv) {
                    found = numbered(op.a) && common(op.b);
                } else if (op.kind == Op::Extract && op.n == 0 && op.a.kind == V::Inst && m.shout_of(op.a.i) == PRODUCT) {
                    const auto& args = m.insts_[op.a.i].op.args;
                    found = (numbered(args[1]) && common(args[2])) || (numbered(args[2]) && common(args[1]));
                } else if (op.kind == Op::Select && op.b.kind == V::Inst && op.c.kind == V::Inst) {
                    found = cut.contains(op.c.i) && one_more(op.b.i, op.c);
                    if (found) below.insert(op.c.i);
                }
                if (found) cut.insert(i);
            }
        }
        for (const uint32_t i : below) cut.erase(i);
        return cut;
    }

    uint32_t price(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        switch (op.kind) {
        case Op::Phi: case Op::Extract: case Op::Gep: case Op::Load: return 0;
        case Op::Cast: return Cast(op.code) == Cast::Bitcast ? 0 : 1;
        case Op::Call: {
            if (m.is_grip(i)) return 0;
            const auto c = m.shout_of(i);
            if (c == ROW) return 0;
            if (c == WORDS) {
                const auto mask = op.args.size() > 4 ? m.int_value(op.args[4]) : std::nullopt;
                return 3 * (mask ? uint32_t(std::popcount(uint32_t(*mask) & 15)) : 4);
            }
            if (c == TYPED) return 8;
            return effects[op.n] == Effect::Reads ? 32 : 1;
        }
        default: return 1;
        }
    }

    std::optional<Part> dearest() const {
        const size_t n = m.insts_.size();
        const auto own = [&](size_t b) { return level[n + b] == OWN; };
        std::optional<Part> best;
        for (const size_t entry : tree.rpo) {
            if (!inside[entry] || entry == header || tree.preds[entry].size() != 1) continue;
            const size_t from = tree.preds[entry][0];
            if (!own(from) || std::any_of(inner.begin(), inner.end(), [&](const Round& r) { return r.inside[entry]; })) continue;
            Part part{entry, from, {}, std::vector<bool>(m.blocks_.size(), false), 0};
            std::vector<size_t> below, work;
            for (const size_t b : tree.rpo)
                if (inside[b] && b != latch && tree.dominates(entry, b)) below.push_back(b), part.inside[b] = true;
            for (const size_t b : below)
                if (own(b)) work.push_back(b);
            while (!work.empty()) {
                const size_t d = work.back();
                work.pop_back();
                for (const size_t b : below)
                    if (part.inside[b] && std::find(deciders[b].begin(), deciders[b].end(), d) != deciders[b].end())
                        part.inside[b] = false, work.push_back(b);
            }
            if (!part.inside[entry]) continue;
            for (const size_t b : below)
                if (part.inside[b]) {
                    part.blocks.push_back(b);
                    for (const uint32_t i : m.blocks_[b].body)
                        if (level[i] == COPY) part.price += price(i);
                }
            if (!best || best->price < part.price) best = std::move(part);
        }
        return best;
    }

    std::vector<size_t> needs(size_t unit) const {
        const size_t n = place.size();
        std::vector<size_t> out;
        const auto add = [&](V v) {
            if (v.kind == V::Inst) out.push_back(v.i);
        };
        const size_t b = unit < n ? place[unit] : unit - n;
        if (unit < n) for_each_operand(m.insts_[unit].op, add);
        else if (const Term* t = fork(b)) add(t->cond);
        for (const size_t d : deciders[b]) out.push_back(n + d);
        if (unit < n && m.insts_[unit].op.kind == Op::Phi)
            for (const size_t d : joined[b]) out.push_back(n + d);
        return out;
    }

    struct Choice {
        std::vector<uint32_t> values;       // (in hand)
        std::vector<bool> each, aside;      // (worked out every round; worked out once for a bush)
        std::vector<size_t> moved;          // (small circles that go along whole)
    };

    Why choose(const Part& part, Choice& c) const {
        const size_t n = place.size(), units = level.size(), blocks = m.blocks_.size();
        const auto where = [&](size_t u) { return u < n ? place[u] : u - n; };
        std::vector<bool> ours(units, false);
        for (size_t u = 0; u < units; ++u) {
            const size_t b = where(u);
            ours[u] = level[u] != OWN && b < part.inside.size() && part.inside[b];
        }
        const size_t source = 2 * units, sink = source + 1, rounds = source + 2;
        const auto small = [&](size_t u) { return round[where(u)]; };
        const auto seat = [&](size_t u) { return small(u) == NOWHERE ? u : rounds + small(u); };
        Flow flow(rounds + inner.size());
        std::vector<size_t> asked;
        for (const size_t b : tree.rpo) {
            std::vector<size_t> all;
            grunts(b, [&](uint32_t i) { all.push_back(i); });
            all.push_back(n + b);
            for (const size_t u : all) {
                std::vector<size_t> want = needs(u);
                std::erase_if(want, [&](size_t v) { return !ours[v]; });
                if (!ours[u]) {
                    asked.insert(asked.end(), want.begin(), want.end());
                    continue;
                }
                flow.join(source, seat(u), small(u) != NOWHERE ? ENDLESS : u < n ? price(uint32_t(u)) : 0);
                flow.join(seat(u), units + u, u < n && held(uint32_t(u)) ? IN_HAND : ENDLESS);
                for (const size_t v : want)
                    if (seat(v) != seat(u)) flow.join(units + v, seat(u), ENDLESS);
            }
        }
        for (const size_t u : asked) flow.join(units + u, sink, ENDLESS);
        const auto wet = flow.fill(source, sink);
        if (!wet) return "a value that no register holds";
        c.each.assign(units, false);
        for (size_t u = 0; u < units; ++u) c.each[u] = !ours[u];
        std::vector<bool> seen(units, false);
        while (!asked.empty()) {
            const size_t u = asked.back();
            asked.pop_back();
            if (seen[u]) continue;
            seen[u] = true;
            if ((*wet)[seat(u)]) {
                if (u >= n) return "a value that no register holds";
                c.values.push_back(uint32_t(u));
                continue;
            }
            c.each[u] = true;
            for (const size_t v : needs(u))
                if (ours[v]) asked.push_back(v);
        }
        std::sort(c.values.begin(), c.values.end());
        c.aside.assign(units, false);
        c.moved.assign(blocks, NOWHERE);
        std::vector<size_t> work(c.values.begin(), c.values.end());
        while (!work.empty()) {
            const size_t u = work.back();
            work.pop_back();
            const size_t b = where(u);
            if (b >= part.inside.size() || !part.inside[b] || c.aside[u]) continue;
            c.aside[u] = true;
            if (level[u] == OWN) return "a program that no longer holds together";
            for (const size_t v : needs(u)) work.push_back(v);
            const size_t k = round[b];
            if (k == NOWHERE || c.moved[b] != NOWHERE) continue;
            for (size_t x = 0; x < blocks; ++x) {
                if (!inner[k].inside[x]) continue;
                c.moved[x] = k;
                grunts(x, [&](uint32_t i) { work.push_back(i); });
                work.push_back(n + x);
            }
        }
        return nullptr;
    }

    // (What is wanted both ways is there two times.)
    std::unordered_map<uint32_t, V> twice(const Part& part, const Choice& c) {
        std::unordered_map<uint32_t, V> with;
        const auto both = [&](uint32_t i) { return c.aside[i] && c.each[i]; };
        for (const size_t b : part.blocks) {
            for (const uint32_t i : std::vector(m.blocks_[b].phis)) {
                if (!both(i)) continue;
                const Inst from = m.insts_[i];
                const V copy = m.phi(b, from.ty);
                m.set_phi(copy, from.op.incoming);
                with.emplace(i, copy);
            }
            const std::vector<uint32_t> body = std::move(m.blocks_[b].body);
            m.blocks_[b].body = {};
            for (const uint32_t i : body) {
                m.blocks_[b].body.push_back(i);
                if (!both(i)) continue;
                const Inst from = m.insts_[i];
                with.emplace(i, m.push(b, from.ty, from.op));
            }
        }
        return with;
    }

    // (How to tell same bush from other bush.)
    Why keys(const Part& part, const Choice& c, std::vector<uint32_t>& out) const {
        const size_t n = place.size();
        for (size_t u = 0; u < c.aside.size(); ++u) {
            if (!c.aside[u]) continue;
            for (const size_t v : needs(u)) {
                const bool outside = v < n && !(place[v] < part.inside.size() && part.inside[place[v]]);
                if (outside && level[v] != DRAW && std::find(out.begin(), out.end(), uint32_t(v)) == out.end()) out.push_back(uint32_t(v));
            }
        }
        for (const uint32_t i : out)
            if (level[i] != COPY || (kind(i) != TypeDef::Int && kind(i) != TypeDef::Float)) return "a value that no register holds";
        return out.size() > MOST_KEYS ? "too many values to keep" : nullptr;
    }

    struct Aside {
        size_t guard = 0, end = 0, join = 0;
        std::vector<size_t> twin, stays;
    };

    static Term way(V c, size_t t, size_t f) { return t == f ? Term::br(t) : Term::cond_br(c, t, f); }
    void comes_from(size_t b, size_t from, size_t instead) {
        for (const uint32_t i : m.blocks_[b].phis)
            for (auto& x : m.insts_[i].op.incoming)
                if (x.second == from) x.second = instead;
    }

    Why put_aside(const Part& part, const Choice& c, Aside& a) {
        const size_t n = place.size();
        const auto stays = [&](size_t b) { return c.moved[b] == NOWHERE; };
        struct Out { size_t head, from, to; };
        std::vector<Out> ways;
        for (size_t k = 0; k < inner.size(); ++k) {
            if (std::find(c.moved.begin(), c.moved.end(), k) == c.moved.end()) continue;
            std::vector<std::pair<size_t, size_t>> out;
            for (size_t b = 0; b < c.moved.size(); ++b)
                if (c.moved[b] == k)
                    for (const size_t s : successors(m.blocks_[b].term))
                        if (c.moved[s] != k) out.emplace_back(b, s);
            if (out.size() != 1) return "a loop with more than one way out";
            ways.push_back({inner[k].header, out[0].first, out[0].second});
        }
        a.guard = m.new_block(), a.end = m.new_block(), a.join = m.new_block();
        a.twin.assign(m.blocks_.size(), NOWHERE);
        a.twin[part.from] = a.guard;
        for (const size_t b : part.blocks) a.twin[b] = stays(b) ? m.new_block() : b;
        const auto to = [&](size_t t) {
            while (t != NOWHERE && t != latch && !part.inside[t] && tree.dominates(part.entry, t)) t = after[t];
            return t != NOWHERE && part.inside[t] ? a.twin[t] : a.end;
        };
        const auto goes = [&](uint32_t i) { return i < n && c.aside[i]; };
        const auto holds = [&](uint32_t i) { return i >= n || (c.each[i] && !c.aside[i]); };
        const auto only = [](const std::vector<uint32_t>& from, const auto& f) {
            std::vector<uint32_t> out;
            std::copy_if(from.begin(), from.end(), std::back_inserter(out), f);
            return out;
        };
        for (const size_t b : part.blocks) {
            const Block block = std::move(m.blocks_[b]);
            const std::vector<uint32_t> phis = only(block.phis, goes), body = only(block.body, goes);
            for (const uint32_t i : phis)
                for (auto& x : m.insts_[i].op.incoming) x.second = a.twin[x.second];
            const auto along = [&](size_t t) { return stays(b) || c.moved[t] != c.moved[b] ? to(t) : t; };
            std::optional<Term> term = block.term;
            if (term && term->kind == Term::Br) term = Term::br(along(term->t));
            else if (term && term->kind == Term::CondBr)
                term = c.aside[n + b] ? way(term->cond, along(term->t), along(term->f)) : Term::br(to(after[b]));
            m.blocks_[b] = {only(block.phis, holds), only(block.body, holds), block.term};
            m.blocks_[a.twin[b]] = {phis, body, term};
        }
        m.terminate(a.guard, Term::cond_br(m.bool_(true), a.twin[part.entry], a.join));
        m.terminate(a.end, Term::br(a.join));
        m.terminate(a.join, Term::br(part.entry));
        std::unordered_map<size_t, size_t> hops;
        for (const Out& w : ways) hops.emplace(w.head, m.new_block());
        const auto on = [&](size_t t) {
            const auto it = hops.find(t);
            return it == hops.end() ? t : it->second;
        };
        for (const size_t b : tree.rpo)
            if (inside[b] && stays(b)) a.stays.push_back(b);
        for (const size_t b : a.stays) {
            auto& t = m.blocks_[b].term;
            if (!t || t->kind == Term::Ret) continue;
            t->t = on(t->t);
            if (t->kind == Term::CondBr) t->f = on(t->f);
        }
        for (const Out& w : ways) {
            m.terminate(hops.at(w.head), Term::br(on(w.to)));
            if (stays(w.to)) comes_from(w.to, w.from, hops.at(w.head));
        }
        if (auto& t = m.blocks_[part.from].term; t && t->kind == Term::CondBr) {
            if (t->t == part.entry) t->t = a.guard;
            if (t->f == part.entry) t->f = a.guard;
        }
        comes_from(part.entry, part.from, a.join);
        for (const size_t b : part.blocks)
            if (stays(b) && !c.each[n + b] && fork(b)) m.blocks_[b].term = Term::br(on(after[b]));
        return nullptr;
    }

    Reach reach(const Module::Analysis& now, const std::vector<bool>& among, size_t start, size_t made_in) const {
        Reach r;
        r.at_end.assign(m.blocks_.size(), NOWHERE);
        for (const size_t b : now.rpo) {
            if (!among[b]) continue;
            if (b == made_in) r.at_end[b] = 1;
            else if (b == start) r.at_end[b] = 0;
            else {
                std::optional<size_t> first;
                bool alike = true;
                for (const size_t p : now.preds[b]) {
                    if (r.at_end[p] == NOWHERE) continue;
                    if (!first) first = r.at_end[p];
                    alike = alike && *first == r.at_end[p];
                }
                if (alike) r.at_end[b] = first.value_or(0);
                else r.joins.push_back(b), r.at_end[b] = r.joins.size() + 1;
            }
        }
        return r;
    }
    std::optional<V> brought(const Module::Analysis& now, const Reach& r, Ty ty, V first, V made, size_t to) {
        std::vector<V> values{first, made};
        for (const size_t b : r.joins) values.push_back(m.phi(b, ty));
        for (size_t k = 0; k < r.joins.size(); ++k) {
            std::vector<std::pair<V, size_t>> came;
            for (const size_t p : now.preds[r.joins[k]]) {
                if (r.at_end[p] == NOWHERE) return std::nullopt;
                if (std::none_of(came.begin(), came.end(), [&](const auto& x) { return x.second == p; }))
                    came.emplace_back(values[r.at_end[p]], p);
            }
            m.set_phi(values[k + 2], std::move(came));
        }
        if (r.at_end[to] == NOWHERE) return std::nullopt;
        return values[r.at_end[to]];
    }

    std::optional<V> nothing_of(Ty ty) {
        switch (m.types_[ty.id].kind) {
        case TypeDef::Int: return m.constant(ty, {Const::Int, 0});
        case TypeDef::Half: case TypeDef::Float: return m.constant(ty, {Const::Float, 0});
        default: return std::nullopt;
        }
    }

    Why keep(const Part& part, const Choice& c, const std::vector<uint32_t>& key) {
        constexpr Why UNSOUND = "a program that no longer holds together";
        const std::vector<uint32_t>& values = c.values;
        std::unordered_map<uint32_t, V> with = twice(part, c);
        Aside a;
        if (const Why w = put_aside(part, c, a)) return w;
        const size_t start = a.twin[part.entry];
        std::vector<V> nothings, now, fresh;
        for (const uint32_t i : values) {
            const auto none = nothing_of(m.insts_[i].ty);
            if (!none) return "a value that no register holds";
            nothings.push_back(*none);
            now.push_back(m.phi(a.join, m.insts_[i].ty));
            with[i] = now.back();
        }
        const auto instead = [&](V v) {
            if (v.kind != V::Inst) return v;
            const auto it = with.find(v.i);
            return it == with.end() ? v : it->second;
        };
        for (const size_t b : a.stays) {
            for (const auto* list : {&m.blocks_[b].phis, &m.blocks_[b].body})
                for (const uint32_t i : *list) map_operands(m.insts_[i].op, instead);
            if (auto& t = m.blocks_[b].term; t && t->kind == Term::CondBr) t->cond = instead(t->cond);
        }
        const Module::Analysis then = m.analyze();
        std::vector<bool> among(m.blocks_.size(), false);
        for (const size_t b : part.blocks) among[a.twin[b]] = true;
        among[a.end] = true;
        for (size_t k = 0; k < values.size(); ++k) {
            const Reach r = reach(then, among, start, a.twin[place[values[k]]]);
            const auto there = brought(then, r, m.insts_[values[k]].ty, nothings[k], V::inst(values[k]), a.end);
            if (!there) return UNSOUND;
            fresh.push_back(*there);
        }
        among = inside;
        among.resize(m.blocks_.size(), true);
        const Reach whole = reach(then, among, header, a.join);
        const auto carry = [&](Ty ty, V first, V made) -> std::optional<V> {
            const V hand = m.phi(header, ty);
            const auto back = brought(then, whole, ty, hand, made, latch);
            if (!back) return std::nullopt;
            m.set_phi(hand, {{first, before}, {*back, latch}});
            return hand;
        };
        auto need = carry(m.int_(1), m.bool_(true), m.bool_(false));
        if (!need) return UNSOUND;
        for (const uint32_t i : key) {
            const Ty ty = m.insts_[i].ty;
            const auto old = carry(ty, *nothing_of(ty), V::inst(i));
            if (!old) return UNSOUND;
            V x = V::inst(i), y = *old;
            if (kind(i) == TypeDef::Float) {
                x = m.cast(a.guard, Cast::Bitcast, x, m.int_(32));
                y = m.cast(a.guard, Cast::Bitcast, y, m.int_(32));
            }
            need = m.bin(a.guard, Bin::Or, *need, m.cmp(a.guard, pred::NE, x, y));
        }
        m.terminate(a.guard, Term::cond_br(*need, start, a.join));
        for (size_t k = 0; k < values.size(); ++k) {
            const auto hand = carry(m.insts_[values[k]].ty, nothings[k], now[k]);
            if (!hand) return UNSOUND;
            m.set_phi(now[k], {{fresh[k], a.end}, {*hand, a.guard}});
        }
        return m.well_formed();
    }

    Why run() {
        pebbles_home();
        if (const Why w = shape()) return w;
        std::unordered_set<uint32_t> copies = bushes();
        while (!copies.empty()) {
            levels(copies);
            const auto part = dearest();
            if (!part) return "no part of the loop that opens with a test of the thread";
            if (std::erase_if(copies, [&](uint32_t i) { return part->inside[place[i]]; }) != 0) continue;
            uint32_t shared = 0;
            for (const size_t b : part->blocks)
                for (const uint32_t i : m.blocks_[b].body)
                    if (level[i] != OWN) shared += price(i);
            if (shared < least) return "too little work to keep";
            Choice c;
            if (const Why w = choose(*part, c)) return w;
            std::vector<uint32_t> key;
            if (const Why w = keys(*part, c, key)) return w;
            if (c.values.size() > MOST_HELD) return "too many values to keep";
            uint32_t spared = 0;
            for (uint32_t i = 0; i < place.size(); ++i)
                if (c.aside[i] && !c.each[i]) spared += price(i);
            if (spared < least + IN_HAND * uint32_t(c.values.size())) return "too little work to keep";
            return keep(*part, c, key);
        }
        return "nothing that depends on the copy alone";
    }
};

Why Module::mesh_keep(uint32_t least) {
    MeshKeep keep{*this, least};
    return keep.run();
}

}  // namespace vicious::shader::emit
