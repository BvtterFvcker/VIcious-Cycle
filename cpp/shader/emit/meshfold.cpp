// (One hunting pack does work of whole tribe. Old cave sends tribe of 64, 96 or 128 hunters; new cave has packs of 32, so
// two to four packs came, and each one asked same elder same thing. Now one pack comes, asks elder one time, and walks
// round fire as often as needed: first round hunters 0 to 31, next round 32 to 63, until no bone is left to carry. Small
// kill, one round: nobody walks for nothing.
//
// What all hunters know alike stays before fire. What each knows by own number goes round. Bones are laid at own place
// only, and how many bones there are is told by first hunter before anybody lays one, so nobody can tell from outside.
//
// Where tribe talks among itself, writes on wall, waits for each other, or asks first hunter after some went home: tribe
// stays as it was.)
#include <algorithm>
#include <bit>
#include <functional>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "shader/emit/env.h"
#include "shader/emit/module.h"
#include "shader/emit/shader.h"

namespace vicious::shader::emit {

namespace {

constexpr uint32_t LANES = 32, LIFTED = 24, WORTH = 900;
constexpr size_t NOWHERE = SIZE_MAX, HOPS = 8, BESIDE = 64;
constexpr Why PARTED = "counts made where threads have parted";
constexpr int64_t COUNTS = 168, CORNERS = 169, VERTEX = 171, FACE = 172;
constexpr int64_t DISPATCH = 93, IN_GROUP = 95, NUMBER = 96, FIRST = 118, WAIT = 80, MOST = 39;

}  // namespace

struct MeshFold {
    Module& m;
    uint32_t threads;
    Module::Analysis tree;
    std::vector<Effect> effects;
    std::vector<size_t> place;             // (which stone each grunt sits on)
    std::vector<bool> alike;               // (same in every hunter's mouth)
    std::vector<bool> together;            // (whole tribe comes by, or nobody)
    std::vector<bool> inside;              // (behind home)
    std::vector<size_t> region, ends;      // (up to home, in marching order; where trails stop)
    std::vector<uint32_t> numbers, zeros;  // (hunter's own number; those always nothing)
    size_t home = 0;                       // (last stone everybody passes side by side)
    uint32_t call = 0;                     // (who says how many bones)

    bool has(const std::vector<uint32_t>& list, V v) const {
        return v.kind == V::Inst && std::find(list.begin(), list.end(), v.i) != list.end();
    }
    bool own(uint32_t i) const { return i < alike.size() && !alike[i]; }
    bool own(V v) const { return v.kind == V::Inst && own(v.i); }
    // (On a side trail that home does not lie behind.)
    bool aside(V v) const {
        if (v.kind != V::Inst || own(v.i) || v.i >= place.size()) return false;
        const size_t b = place[v.i];
        return b != NOWHERE && !inside[b] && !tree.dominates(b, home);
    }

    bool comes_back(size_t from) const {
        std::vector<bool> seen(m.blocks_.size(), false);
        std::vector<size_t> work;
        for (const size_t s : successors(m.blocks_[from].term)) work.push_back(s);
        while (!work.empty()) {
            const size_t b = work.back();
            work.pop_back();
            if (b == from) return true;
            if (seen[b]) continue;
            seen[b] = true;
            for (const size_t s : successors(m.blocks_[b].term)) work.push_back(s);
        }
        return false;
    }

    void who_is_alike() {
        alike.assign(m.insts_.size(), false);
        together.assign(m.blocks_.size(), false);
        for (const size_t b : tree.rpo) {
            together[b] = std::all_of(tree.preds[b].begin(), tree.preds[b].end(), [&](size_t p) {
                const auto& t = m.blocks_[p].term;
                return together[p] && !(t && t->kind == Term::CondBr && own(t->cond));
            });
            for (const auto* list : {&m.blocks_[b].phis, &m.blocks_[b].body})
                for (const uint32_t i : *list) {
                    const Op& op = m.insts_[i].op;
                    bool could = true;
                    switch (op.kind) {
                    case Op::Phi: could = together[b]; break;
                    case Op::Store: case Op::AtomicRmw: case Op::CmpXchg: could = false; break;
                    case Op::Call: {
                        const auto c = m.shout_of(i);
                        if (c == NUMBER || c == IN_GROUP || c == DISPATCH) could = false;
                        else could = c == FIRST || c == COUNTS || effects[op.n] == Effect::Pure || effects[op.n] == Effect::Reads;
                        break;
                    }
                    default: break;
                    }
                    if (could) for_each_operand(op, [&](V v) { could = could && !own(v); });
                    alike[i] = could;
                }
        }
    }

    // (Hunter's own place, or one a fixed many further on.)
    bool own_place(V v) const {
        if (has(numbers, v)) return true;
        if (v.kind != V::Inst || m.insts_[v.i].op.kind != Op::Bin || Bin(m.insts_[v.i].op.code) != Bin::Add) return false;
        const Op& op = m.insts_[v.i].op;
        const auto on = [&](V a, V k) {
            const auto n = m.int_k(k);
            return has(numbers, a) && n && n->second < 0x1000;
        };
        return on(op.a, op.b) || on(op.b, op.a);
    }

    Why plan() {
        tree = m.analyze();
        effects = m.effects();
        if (tree.rpo.empty() || !tree.preds[0].empty() || !m.blocks_[0].phis.empty()) return "first stone lies in a circle";
        place.assign(m.insts_.size(), NOWHERE);
        struct At { size_t block, at; V where; };
        std::vector<At> outputs;
        std::vector<std::pair<At, uint32_t>> counts;
        bool first_lane = false;
        for (const size_t b : tree.rpo) {
            for (const uint32_t i : m.blocks_[b].phis) place[i] = b;
            const auto& body = m.blocks_[b].body;
            for (size_t at = 0; at < body.size(); ++at) {
                const uint32_t i = body[at];
                const Op& op = m.insts_[i].op;
                place[i] = b;
                if (op.kind == Op::Store || op.kind == Op::AtomicRmw || op.kind == Op::CmpXchg) return "shared memory";
                if (op.kind == Op::Load && !m.carved(op.a)) return "shared memory";
                if (op.kind != Op::Call) continue;
                const auto c = m.shout_of(i);
                if (!c) return "a call with no number";
                switch (*c) {
                case COUNTS: counts.push_back({{b, at, {}}, i}); break;
                case CORNERS: outputs.push_back({b, at, op.args[1]}); break;
                case VERTEX: case FACE: outputs.push_back({b, at, op.args[5]}); break;
                case NUMBER: numbers.push_back(i); break;
                case IN_GROUP: {
                    const auto axis = m.int_value(op.args[1]);
                    if (!axis) return "a thread's number along an axis nobody named";
                    (*axis == 0 ? numbers : zeros).push_back(i);
                    break;
                }
                case DISPATCH: return "a thread's number in the whole dispatch";
                case WAIT: return "a barrier";
                case FIRST: first_lane = true; break;
                default:
                    if (effects[op.n] == Effect::Lanes) return "lanes that talk";
                    if (effects[op.n] == Effect::Writes) return "a write";
                }
            }
        }
        if (counts.size() != 1) return "counts not set in one place";
        if (numbers.empty()) return "no thread asks for its number";
        const size_t set = counts[0].first.block, at = counts[0].first.at;
        call = counts[0].second;
        for (const size_t b : tree.rpo)
            if (successors(m.blocks_[b].term).len == 0) ends.push_back(b);
        if (ends.empty()) return "a program that never ends";
        const auto for_all = [&](size_t b) {
            return std::all_of(ends.begin(), ends.end(), [&](size_t e) { return tree.dominates(b, e); });
        };
        if (!for_all(set) || comes_back(set)) return "counts not set once by every thread";
        for (const At& o : outputs) {
            if (!tree.dominates(set, o.block) || (o.block == set && o.at < at)) return "an output before the counts";
            if (!own_place(o.where)) return "an output at another place than the thread's";
        }
        who_is_alike();
        for (const size_t b : tree.rpo)
            if (together[b] && for_all(b)) home = b;
        inside.assign(m.blocks_.size(), false);
        for (const size_t b : tree.rpo) {
            inside[b] = b != home && tree.dominates(home, b);
            if (inside[b]) continue;
            if (!together[b]) return "threads that part before the counts";
            region.push_back(b);
        }
        if (region.empty() || region.back() != home) return "threads that part before the counts";
        if (first_lane && ends.size() > 1) return "the first lane asked once others have ended";
        for (const size_t k : {size_t(1), size_t(2)}) {
            const V n = m.insts_[call].op.args[k];
            if (m.most_of(n) == 0u) return "a program that draws nothing";
            if (const Why w = can_raise(n)) return w;
        }
        return nullptr;
    }

    // (Never cut by nothing: at least one is there for sure.)
    bool some(V v) const {
        const auto sure = [&](V x) {
            const auto n = m.int_value(x);
            return n && *n > 0;
        };
        if (sure(v)) return true;
        if (v.kind != V::Inst) return false;
        const Op& op = m.insts_[v.i].op;
        if (op.kind == Op::Call) return m.shout_of(v.i) == MOST && (sure(op.args[1]) || sure(op.args[2]));
        return op.kind == Op::Bin && Bin(op.code) == Bin::Or && (sure(op.a) || sure(op.b));
    }
    // (Small puddle on trail, some jump left and some right, all meet behind it: everybody wades through both and keeps
    // what is his. Then nobody was apart when it is told how many bones. False: no such puddle.)
    bool wade() {
        tree = m.analyze();
        effects = m.effects();
        who_is_alike();
        size_t set = NOWHERE;
        for (const size_t b : tree.rpo)
            for (const uint32_t i : m.blocks_[b].body)
                if (m.shout_of(i) == COUNTS) set = b;
        const auto dry = [&](uint32_t i) {
            const Op& op = m.insts_[i].op;
            switch (op.kind) {
            case Op::Bin: {
                const Bin what = Bin(op.code);
                if (m.types_[m.insts_[i].ty.id].kind != TypeDef::Int) return true;
                return what == Bin::UDiv || what == Bin::URem ? some(op.b) : what != Bin::SDiv;
            }
            case Op::Cast: case Op::Cmp: case Op::Select: case Op::Extract: return true;
            case Op::Call: return m.shout_of(i) == FIRST ? !own(op.args[1]) : effects[op.n] == Effect::Pure && !m.is_grip(i);
            default: return false;
            }
        };
        for (const size_t b : tree.rpo) {
            const std::optional<Term> t = m.blocks_[b].term;
            if (!t || t->kind != Term::CondBr || t->t == t->f || !own(t->cond) || set == NOWHERE || tree.dominates(set, b)) continue;
            const auto behind = [&](size_t s) {
                const Block& x = m.blocks_[s];
                return tree.preds[s].size() == 1 && x.phis.empty() && x.term && x.term->kind == Term::Br ? x.term->t : NOWHERE;
            };
            const size_t l = behind(t->t), r = behind(t->f);
            const size_t join = l == t->f ? l : r == t->t ? r : l == r ? l : NOWHERE;
            if (join == NOWHERE || join == b) continue;
            std::vector<uint32_t> both;
            for (const size_t s : {t->t, t->f})
                if (s != join) both.insert(both.end(), m.blocks_[s].body.begin(), m.blocks_[s].body.end());
            if (both.size() > BESIDE || !std::all_of(both.begin(), both.end(), dry)) continue;
            const std::vector<uint32_t> phis = m.blocks_[join].phis;
            if (std::any_of(phis.begin(), phis.end(), [&](uint32_t i) {
                    const auto kind = m.types_[m.insts_[i].ty.id].kind;
                    return kind == TypeDef::Ptr || kind == TypeDef::Struct;
                }))
                continue;
            m.blocks_[b].body.insert(m.blocks_[b].body.end(), both.begin(), both.end());
            const size_t from[2] = {t->t == join ? b : t->t, t->f == join ? b : t->f};
            for (const uint32_t i : phis) {
                std::vector<std::pair<V, size_t>> ways;
                V has[2]{};
                for (const auto& x : m.insts_[i].op.incoming) {
                    if (x.second == from[0]) has[0] = x.first;
                    else if (x.second == from[1]) has[1] = x.first;
                    else ways.push_back(x);
                }
                ways.emplace_back(has[0] == has[1] ? has[0] : m.select(b, t->cond, has[0], has[1]), b);
                m.insts_[i].op.incoming = std::move(ways);
            }
            for (const size_t s : {t->t, t->f})
                if (s != join) m.blocks_[s] = {{}, {}, Term::ret()};
            m.blocks_[b].term = Term::br(join);
            return true;
        }
        return false;
    }

    // (Can `v` be known at home, as first hunter knows it? Whoever asks first hunter: he is first in each pack he is in,
    // so he hears himself.)
    Why can_raise(V v) const {
        std::unordered_set<uint32_t> seen;
        std::vector<V> work{v};
        while (!work.empty()) {
            const V x = work.back();
            work.pop_back();
            if (x.kind != V::Inst || !seen.insert(x.i).second || has(numbers, x) || has(zeros, x)) continue;
            const bool below = inside[place[x.i]], mine = own(x.i);
            if (!below && !mine) continue;
            if (below && m.insts_[x.i].op.kind == Op::Phi) return PARTED;
            for_each_operand(m.insts_[x.i].op, [&](V o) { work.push_back(o); });
        }
        return nullptr;
    }

    V raise(V v, std::unordered_map<uint32_t, V>& done) {
        if (v.kind != V::Inst) return v;
        if (const auto it = done.find(v.i); it != done.end()) return it->second;
        const size_t b = place[v.i];
        const bool below = inside[b], mine = own(v.i);
        V now = v;
        if (has(numbers, v) || has(zeros, v)) {
            now = m.i32(0);
        } else if (!mine && !below) {
            now = v;
        } else if (mine && m.shout_of(v.i) == FIRST) {
            now = raise(m.insts_[v.i].op.args[1], done);
        } else if (m.insts_[v.i].op.kind == Op::Phi) {
            const auto ways = m.insts_[v.i].op.incoming;
            now = m.phi(b, m.insts_[v.i].ty);
            done.emplace(v.i, now);
            std::vector<std::pair<V, size_t>> raised;
            for (const auto& [x, from] : ways) raised.emplace_back(raise(x, done), from);
            m.set_phi(now, std::move(raised));
            return now;
        } else {
            const Ty ty = m.insts_[v.i].ty;
            Op op = m.insts_[v.i].op;
            map_operands(op, [&](V x) { return raise(x, done); });
            if (mine) {
                now = m.push(below ? home : b, ty, std::move(op));
            } else {
                std::erase(m.blocks_[b].body, v.i);
                m.blocks_[home].body.push_back(v.i);
                m.insts_[v.i].op = std::move(op);
            }
        }
        done.emplace(v.i, now);
        return now;
    }

    // (How many bones, said at home; and how many hunters have any to lay.)
    V settle_counts() {
        std::erase(m.blocks_[place[call]].body, call);
        std::unordered_map<uint32_t, V> done;
        const V v = raise(m.insts_[call].op.args[1], done), p = raise(m.insts_[call].op.args[2], done);
        m.insts_[call].op.args[1] = v;
        m.insts_[call].op.args[2] = p;
        const auto kv = m.int_k(v), kp = m.int_k(p);
        V limit;
        if (kv && kp) {
            limit = m.i32(uint32_t(std::min<uint64_t>(std::max(kv->second, kp->second), threads)));
        } else {
            const V most = m.select(home, m.cmp(home, pred::IUGT, v, p), v, p), all = m.i32(threads);
            limit = m.select(home, m.cmp(home, pred::IULT, most, all), most, all);
        }
        m.blocks_[home].body.push_back(call);
        return limit;
    }

    std::vector<size_t> joins() const {
        std::vector<size_t> rank(m.blocks_.size(), NOWHERE), after(m.blocks_.size(), NOWHERE);
        for (size_t n = 0; n < region.size(); ++n) rank[region[n]] = n;
        for (size_t n = region.size() - 1; n-- > 0;) {
            size_t join = NOWHERE;
            for (const size_t s : successors(m.blocks_[region[n]].term)) {
                size_t other = s;
                if (join == NOWHERE) join = s;
                while (join != other) {
                    if (rank[join] < rank[other]) join = after[join];
                    else other = after[other];
                }
            }
            after[region[n]] = join;
        }
        return after;
    }
    std::vector<size_t> between(size_t from, size_t join) const {
        std::vector<bool> seen(m.blocks_.size(), false);
        std::vector<size_t> work{from}, out;
        while (!work.empty()) {
            const size_t b = work.back();
            work.pop_back();
            for (const size_t s : successors(m.blocks_[b].term))
                if (s != join && !seen[s]) seen[s] = true, work.push_back(s);
        }
        for (const size_t b : region)
            if (seen[b]) out.push_back(b);
        return out;
    }

    // (What each hunter knows by own number leaves stone `b` for its twin at fire. Handles made on a side trail are made
    // there one more time: they can't be carried home.)
    void move_own(size_t b, const std::vector<size_t>& twin, std::unordered_map<uint32_t, V>* again) {
        const size_t to = twin[b];
        std::vector<uint32_t> stay;
        for (const uint32_t i : m.blocks_[b].phis) {
            if (!own(i)) {
                stay.push_back(i);
                continue;
            }
            for (auto& x : m.insts_[i].op.incoming) x.second = twin[x.second];
            m.blocks_[to].phis.push_back(i);
        }
        m.blocks_[b].phis = std::move(stay);
        stay = {};
        const std::vector<uint32_t> body = std::move(m.blocks_[b].body);
        for (const uint32_t i : body) {
            if (own(i)) {
                m.blocks_[to].body.push_back(i);
                continue;
            }
            stay.push_back(i);
            if (again && m.is_grip(i)) {
                const Inst copy = m.insts_[i];
                again->emplace(i, m.push(to, copy.ty, copy.op));
            }
        }
        m.blocks_[b].body = std::move(stay);
    }

    // (Known alike, but only on a side trail: carried home, nothing in hand for who came other way.)
    std::optional<V> carry(V v, std::unordered_map<uint32_t, V>& carried) {
        if (!aside(v)) return v;
        if (const auto it = carried.find(v.i); it != carried.end()) return it->second;
        const Ty ty = m.insts_[v.i].ty;
        V nothing;
        switch (m.types_[ty.id].kind) {
        case TypeDef::Int: nothing = m.constant(ty, {Const::Int, 0}); break;
        case TypeDef::Half: case TypeDef::Float: nothing = m.constant(ty, {Const::Float, 0}); break;
        default: return std::nullopt;
        }
        const size_t from = place[v.i];
        std::unordered_map<size_t, V> there{{from, v}};
        const auto have = [&](size_t b) {
            const auto it = there.find(b);
            return it == there.end() ? nothing : it->second;
        };
        bool past = false;
        for (const size_t b : region) {
            if (!past) {
                past = b == from;
                continue;
            }
            std::vector<std::pair<V, size_t>> came;
            for (const size_t p : tree.preds[b])
                if (std::none_of(came.begin(), came.end(), [&](const auto& x) { return x.second == p; }))
                    came.emplace_back(have(p), p);
            if (came.empty()) continue;
            if (std::all_of(came.begin(), came.end(), [&](const auto& x) { return x.first == came[0].first; })) {
                there[b] = came[0].first;
                continue;
            }
            const V joined = m.phi(b, ty);
            m.set_phi(joined, std::move(came));
            there[b] = joined;
        }
        const V now = have(home);
        carried.emplace(v.i, now);
        return now;
    }

    // (Walks trail from first stone to home and lays own things of each at fire, side trails where they were.)
    std::optional<size_t> part(size_t header) {
        const std::vector<size_t> after = joins();
        std::vector<size_t> twin(m.blocks_.size(), NOWHERE), made{header};
        std::unordered_map<uint32_t, V> again;
        size_t at = header, b = 0;
        for (;;) {
            twin[b] = at;
            move_own(b, twin, nullptr);
            if (b == home) break;
            const size_t join = after[b];
            const std::vector<size_t> sides = between(b, join);
            const auto any = [&](const std::vector<uint32_t>& list) {
                return std::any_of(list.begin(), list.end(), [&](uint32_t i) { return own(i); });
            };
            const bool apart = any(m.blocks_[join].phis) || std::any_of(sides.begin(), sides.end(), [&](size_t s) {
                return any(m.blocks_[s].phis) || any(m.blocks_[s].body);
            });
            if (apart) {
                const size_t next = m.new_block();
                for (const size_t s : sides) twin[s] = m.new_block(), made.push_back(twin[s]);
                made.push_back(next);
                const auto to = [&](size_t t) { return t == join ? next : twin[t]; };
                const auto turn = [&](size_t s) {
                    Term t = *m.blocks_[s].term;
                    t.t = to(t.t);
                    if (t.kind == Term::CondBr) t.f = to(t.f);
                    m.blocks_[twin[s]].term = t;
                };
                turn(b);
                for (const size_t s : sides) turn(s);
                for (const size_t s : sides) move_own(s, twin, &again);
                at = next;
            }
            b = join;
        }
        std::unordered_map<uint32_t, V> carried;
        bool lost = false;
        const auto settle = [&](V v) {
            if (v.kind == V::Inst)
                if (const auto it = again.find(v.i); it != again.end()) return it->second;
            const auto now = carry(v, carried);
            lost |= !now;
            return now.value_or(v);
        };
        for (const size_t x : made) {
            std::vector<uint32_t> all = m.blocks_[x].phis;
            all.insert(all.end(), m.blocks_[x].body.begin(), m.blocks_[x].body.end());
            for (const uint32_t i : all) {
                Op op = m.insts_[i].op;
                map_operands(op, settle);
                m.insts_[i].op = std::move(op);
            }
            if (m.blocks_[x].term && m.blocks_[x].term->kind == Term::CondBr) {
                const V c = settle(m.blocks_[x].term->cond);
                m.blocks_[x].term->cond = c;
            }
        }
        if (lost) return std::nullopt;
        return at;
    }

    // (Asked of wall in every round though wall says same each time: asked once before fire, as many as two hands and
    // some toes can hold.)
    void lift(size_t before, size_t header, size_t latch, V lane) {
        tree = m.analyze();
        effects = m.effects();
        std::vector<bool> same(m.insts_.size(), false);
        std::vector<size_t> where(m.insts_.size(), NOWHERE);
        std::vector<uint32_t> fields(m.insts_.size(), 0), always;
        for (const size_t b : tree.rpo) {
            const bool round = tree.dominates(header, b);
            for (const auto* list : {&m.blocks_[b].phis, &m.blocks_[b].body})
                for (const uint32_t i : *list) {
                    const Op& op = m.insts_[i].op;
                    if (op.kind == Op::Extract && op.a.kind == V::Inst) fields[op.a.i] |= 1u << std::min(op.n, 31u);
                    if (!round) {
                        same[i] = V::inst(i) != lane;
                        continue;
                    }
                    bool keeps = op.kind != Op::Phi && op.kind != Op::Store && op.kind != Op::AtomicRmw && op.kind != Op::CmpXchg;
                    if (op.kind == Op::Call)
                        keeps = m.shout_of(i) == FIRST || effects[op.n] == Effect::Pure || effects[op.n] == Effect::Reads;
                    if (keeps) for_each_operand(op, [&](V v) { keeps = keeps && (v.kind != V::Inst || same[v.i]); });
                    if (!keeps) continue;
                    same[i] = true;
                    where[i] = b;
                    if (op.kind == Op::Call && effects[op.n] == Effect::Reads && tree.dominates(b, latch)) always.push_back(i);
                }
        }
        uint32_t held = 0;
        for (const uint32_t read : always) {
            const uint32_t wide = std::max(1u, uint32_t(std::popcount(fields[read])));
            if (held + wide > LIFTED) continue;
            held += wide;
            std::vector<uint32_t> group;
            const std::function<void(uint32_t)> gather = [&](uint32_t i) {
                if (where[i] == NOWHERE) return;
                const size_t from = where[i];
                where[i] = NOWHERE;
                for_each_operand(m.insts_[i].op, [&](V v) {
                    if (v.kind == V::Inst) gather(v.i);
                });
                std::erase(m.blocks_[from].body, i);
                group.push_back(i);
            };
            gather(read);
            auto& body = m.blocks_[before].body;
            body.insert(body.end(), group.begin(), group.end());
        }
    }

    Why run() {
        if (const Why w = plan()) return w;
        const V zero = m.i32(0), step = m.i32(LANES);
        const V limit = settle_counts();
        const std::optional<Term> rest = m.blocks_[home].term;
        const size_t before = m.new_block(), header = m.new_block(), out = m.new_block();
        Term enter = Term::br(before);
        if (const auto k = m.int_k(limit); !k || k->second == 0) enter = Term::cond_br(m.cmp(home, pred::NE, limit, zero), before, out);
        m.terminate(out, Term::ret());
        const Op number = m.insts_[numbers[0]].op;
        const V lane = m.push(before, m.int_(32), number);
        m.terminate(before, Term::br(header));
        const V base = m.phi(header, m.int_(32));
        const V thread = m.bin(header, Bin::Add, base, lane);
        const auto last = part(header);
        if (!last) return "a value no join can carry";
        m.terminate(home, enter);
        m.blocks_[*last].term = rest;
        for (size_t b = 0; b < inside.size(); ++b)
            if (inside[b])
                for (const uint32_t i : m.blocks_[b].phis)
                    for (auto& x : m.insts_[i].op.incoming)
                        if (x.second == home) x.second = *last;
        for (size_t& b : ends)
            if (b == home) b = *last;
        size_t latch = ends[0];
        if (ends.size() > 1) {
            latch = m.new_block();
            for (const size_t b : ends) m.terminate(b, Term::br(latch));
        }
        const V next = m.bin(latch, Bin::Add, base, step);
        m.terminate(latch, Term::cond_br(m.cmp(latch, pred::IULT, next, limit), header, out));
        m.set_phi(base, {{zero, before}, {next, latch}});
        const auto now = [&](V v) { return has(numbers, v) ? thread : has(zeros, v) ? zero : v; };
        for (const Block& b : m.blocks_)
            for (const auto* list : {&b.phis, &b.body})
                for (const uint32_t i : *list)
                    if (V::inst(i) != lane) map_operands(m.insts_[i].op, now);
        for (Block& b : m.blocks_)
            if (b.term && b.term->kind == Term::CondBr) b.term->cond = now(b.term->cond);
        lift(before, header, latch, lane);
        return m.well_formed();
    }
};

void (*mesh_fold_seen)(const Module&, const Module*, uint32_t, Why) = nullptr;
void (*mesh_keep_seen)(Why) = nullptr;

// (Card of herds of 32 lone: where 64 hunters fit in one pack, tribe never came four times.) VICIOUS_STEP_I8=0:
// tribe as it was.
bool mesh_fold_on() {
    static const bool on = switch_on("VICIOUS_STEP_I8");
    return on && !amd_forms();
}

// (VICIOUS_STEP_I8B=0: each round grunts for for itself.)
bool mesh_keep_on() {
    static const bool on = switch_on("VICIOUS_STEP_I8B");
    return on;
}

void Shader::fold_mesh(uint32_t passes) {
    if (!threads || !mesh || (*threads)[1] != 1 || (*threads)[2] != 1) return;
    const uint32_t many = (*threads)[0];
    Module whole = m;
    Why why = m.mesh_fold(many);
    if (!why) why = m.empties_named();
    if (!why) {
        threads = std::array<uint32_t, 3>{LANES, 1, 1};
        tell_group();
        m.optimise(passes & (opt::DEAD | opt::FOLD | opt::REUSE));
        why = m.draws_nothing();
    }
    if (!why && mesh_keep_on()) {
        // (Bushes in one kill: what they share stays in hand.)
        Module held = m;
        const Why not_held = held.mesh_keep(WORTH);
        if (!not_held) {
            m = std::move(held);
            m.optimise(passes & (opt::DEAD | opt::FOLD));
        }
        if (mesh_keep_seen) mesh_keep_seen(not_held);
    }
    if (mesh_fold_seen) mesh_fold_seen(whole, why ? nullptr : &m, many, why);
    if (!why) return;
    m = std::move(whole);
    threads = std::array<uint32_t, 3>{many, 1, 1};
    tell_group();
}

// (No bone at all in chant that says how many: some caves choke on it.)
Why Module::draws_nothing() {
    for (const Block& b : blocks_)
        for (const uint32_t i : b.body) {
            const Op& op = insts_[i].op;
            if (op.kind != Op::Call || op.args.empty() || int_value(op.args[0]) != COUNTS) continue;
            const V v = op.args[1], p = op.args[2];
            if (most_of(v) == 0u || most_of(p) == 0u) return "a program that draws nothing";
        }
    return nullptr;
}

Why Module::empties_named() {
    Why why = nullptr;
    const auto named = [&](V v) {
        if (v.kind != V::Const || consts_[v.i].second.kind != Const::Undef) return v;
        const Ty ty = consts_[v.i].first;
        const TypeDef::Kind kind = types_[ty.id].kind;
        if (kind == TypeDef::Int) return constant(ty, {Const::Int, 0, {}});
        if (kind == TypeDef::Float || kind == TypeDef::Half) return constant(ty, {Const::Float, 0, {}});
        why = "a value that is not always defined";
        return v;
    };
    for (size_t b = 0; b < blocks_.size(); ++b) {
        for (const auto* list : {&blocks_[b].phis, &blocks_[b].body})
            for (const uint32_t i : *list) {
                Op op = insts_[i].op;
                if (op.kind == Op::Phi)
                    for (auto& in : op.incoming) in.first = named(in.first);
                else if (op.kind == Op::Select)
                    op.a = named(op.a), op.b = named(op.b), op.c = named(op.c);
                else
                    continue;
                insts_[i].op = std::move(op);
            }
        if (auto& term = blocks_[b].term; term && term->kind == Term::CondBr) term->cond = named(term->cond);
    }
    return why;
}

Why Module::mesh_fold(uint32_t threads) {
    if (threads <= LANES || threads % LANES != 0) return "one round is all there is";
    Why first = nullptr;
    for (size_t hop = 0;; ++hop) {
        MeshFold fold{*this, threads, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, 0, 0};
        const Why why = fold.run();
        if (!why) return nullptr;
        if (!first) first = why;
        if (why != PARTED || hop == HOPS || !MeshFold{*this, threads, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, 0, 0}.wade()) return first;
    }
}

}  // namespace vicious::shader::emit
