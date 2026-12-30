// First-lane reads of values made of scalars (made.h).
#include "shader/emit/made.h"

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <tuple>
#include <unordered_map>

#include "shader/gfx10/isa.h"

namespace vicious::shader::emit {
// (lower_regions.cpp; lower.h includes made.h.) The per-lane branches'
// regions: each branch block and the blocks only some of its lanes reach. The
// values an atom names.
std::optional<std::vector<std::pair<size_t, std::vector<bool>>>> lane_regions(const structure::Structured& st);
std::vector<ir::Value> atom_values(const structure::Atom& a);
}  // namespace vicious::shader::emit

namespace vicious::shader::emit::made {
namespace {

using ir::Reg;
using ir::Value;
using structure::Atom;
using structure::AtomKind;
using structure::Bool;
using Operand = gfx10::Operand;
using Facts = std::vector<std::pair<Bool, bool>>;
using Site = std::pair<size_t, size_t>;

constexpr uint8_t EXEC = gfx10::kExec;
constexpr size_t NO_INST = SIZE_MAX;

// Under what a lane holds what the scalars make: every lane that holds the
// value at all, or the lanes in which `when` held when it was written.
struct Tag {
    bool every = true;
    Bool when = 0;
    bool operator==(const Tag&) const = default;
    static Tag When(Bool b) { return Tag{false, b}; }
};

// An instruction that can make a value of scalars: a plain vector instruction
// and the VGPR dword it writes, lane by lane, from its operands alone; a
// compare and (the low dword of) the lane mask it writes; a select on the
// lane mask `m`, writing `w`.
struct Kind {
    enum Of : uint8_t { Plain, Compare, Select };
    Of of = Plain;
    Value w = 0, m = 0;
};

std::optional<Kind> kind(const ir::Inst& inst) {
    const auto& v = inst.fields;
    if (v.form != VICIOUS_GFX10_F_VALU) return std::nullopt;
    const std::string_view name = inst.name;
    if (v.dpp != VICIOUS_GFX10_DPP_NONE || v.has_sdwa) return std::nullopt;
    // (EXEC as an operand is a lane mask read as a number)
    for (uint32_t s = 0; s < v.list_len; ++s) {
        const Operand& o = v.list[s];
        if ((o.kind == VICIOUS_GFX10_OP_SCALAR && (o.a == EXEC || o.a == EXEC + 1)) ||
            (o.kind == VICIOUS_GFX10_OP_CONST && o.a == 252))
            return std::nullopt;
    }
    if (name.starts_with("v_cmp_")) {
        // (not v_cmpx: that one writes EXEC)
        if (v.dst.kind != VICIOUS_GFX10_OP_SCALAR) return std::nullopt;
        const Value m = inst.write(ir::S(v.dst.a));
        if (m == ir::kNone) return std::nullopt;
        return Kind{Kind::Compare, 0, m};
    }
    if (name.starts_with("v_cmp") || name.starts_with("v_mbcnt") || name.find("lane") != std::string_view::npos ||
        name.find("_co_") != std::string_view::npos || name.find("_ci_") != std::string_view::npos ||
        v.dst.kind != VICIOUS_GFX10_OP_VECTOR)
        return std::nullopt;
    if (inst.writes.size() != 1 || !ir::is_v(inst.writes[0].first)) return std::nullopt;
    const Value w = inst.writes[0].second;
    // (a result of 16 bits keeps the other half of the register's old value,
    // which a lane outside EXEC does not have as the scalars made it)
    if (partial(name)) return std::nullopt;
    if (name == "v_cndmask_b32") {
        if (v.list_len <= 2 || v.list[2].kind != VICIOUS_GFX10_OP_SCALAR) return std::nullopt;
        const Value m = inst.read(ir::S(v.list[2].a));
        if (m == ir::kNone) return std::nullopt;
        return Kind{Kind::Select, w, m};
    }
    return Kind{Kind::Plain, w, 0};
}

// The registers of the lane mask a select reads (not operands made of
// scalars: the compare that wrote the mask is asked instead).
std::optional<uint8_t> select_mask(const ir::Inst& inst) {
    const auto& v = inst.fields;
    if (v.form == VICIOUS_GFX10_F_VALU && inst.name == "v_cndmask_b32" && v.list_len > 2 &&
        v.list[2].kind == VICIOUS_GFX10_OP_SCALAR)
        return v.list[2].a;
    return std::nullopt;
}

// Joins implied() takes apart one inside the other, and the steps it takes
// for one question, before the answer is "not known".
constexpr size_t DEPTH = 6;
constexpr size_t STEPS = 256;

struct Def {
    size_t block = 0;
    size_t inst = NO_INST;  // none: a join or a program input
};

struct Copied {
    size_t head;
    std::vector<std::pair<Bool, size_t>> outside;
    bool handed_round;
};

// What the questions share: the program, its structure and their indexes.
struct Ctx {
    const ir::Program& p;
    const structure::Structured& st;
    std::unordered_map<Value, Def> def;
    std::unordered_map<Value, Bool> masks;
    std::unordered_map<Value, const std::vector<Bool>*> phi_masks;
    std::vector<size_t> idom;
    structure::Meets seen;

    bool dominates(size_t a, size_t b) const {
        for (;;) {
            if (a == b) return true;
            const size_t d = b < idom.size() ? idom[b] : SIZE_MAX;
            if (d == b || d == SIZE_MAX) return false;
            b = d;
        }
    }
    std::optional<Bool> mask(Value v) const {
        const auto it = masks.find(v);
        if (it == masks.end()) return std::nullopt;
        return it->second;
    }
    const Def* def_of(Value v) const {
        const auto it = def.find(v);
        return it == def.end() ? nullptr : &it->second;
    }
    // `e` as the bare bit of a joined lane mask z (its value and block).
    std::optional<std::pair<Value, size_t>> join(Bool e) const {
        Atom atom;
        Bool lo = 0, hi = 0;
        if (!st.bools.node(e, atom, lo, hi) || atom.kind != AtomKind::Phi || lo != structure::kFalse ||
            hi != structure::kTrue)
            return std::nullopt;
        const Value z = atom.a;
        if (mask(z) != e) return std::nullopt;
        const Def* d = def_of(z);
        if (!d || d->inst != NO_INST) return std::nullopt;
        return std::pair{z, d->block};
    }
    // whether a lane bit `e` is built from may have been written again under
    // one of `blocks`
    bool stale(Bool e, const std::vector<size_t>& blocks) const {
        for (const Atom& a : st.bools.support(e))
            for (const Value v : atom_values(a)) {
                const Def* d = def_of(v);
                if (!d) continue;
                for (const size_t j : blocks)
                    if (dominates(j, d->block)) return true;
            }
        return false;
    }
};

// The masks a joined mask's bit can be a copy of: `x` is a lane mask joined
// at a block's entry (EXEC put back after a branch's arms or around a loop).
// A lane's bit of it is the bit of the mask that came over the edge the lane
// arrived by. Where that mask is again a joined mask's bare bit (loops that
// put EXEC back as they found it hand the same bit round), the lane's bit is
// in the end a copy of a mask that came in from outside those joins.
//
// Returns those masks with the blocks their edges leave, or none if there is
// none or the copies cannot be followed. A join is only followed into another
// whose block lies under x's (dominated by it) and dominates the edge that
// brings its bit, so an outside mask still says now what it said then if none
// of its lane bits is written under x's block: the caller's check.
std::optional<Copied> copied_from(const Ctx& c, Value x) {
    const auto xm = c.mask(x);
    if (!xm) return std::nullopt;
    const auto top = c.join(*xm);
    if (!top) return std::nullopt;
    const size_t head = top->second;
    std::vector<Value> inside{x}, work{x};
    std::vector<std::pair<Bool, size_t>> outside;
    bool handed_round = false;
    while (!work.empty()) {
        const Value y = work.back();
        work.pop_back();
        const auto pm = c.phi_masks.find(y);
        if (pm == c.phi_masks.end()) return std::nullopt;
        const Def* dy = c.def_of(y);
        if (!dy) return std::nullopt;
        const std::vector<Bool>& edges = *pm->second;
        const auto& preds = c.p.blocks[dy->block].preds;
        if (edges.size() != preds.size()) return std::nullopt;
        for (size_t k = 0; k < edges.size(); ++k) {
            const Bool e = edges[k];
            const size_t q = preds[k];
            const auto z = c.join(e);
            if (z && c.phi_masks.contains(z->first) && c.dominates(head, z->second) && c.dominates(z->second, q)) {
                handed_round = true;
                if (std::find(inside.begin(), inside.end(), z->first) == inside.end()) {
                    inside.push_back(z->first);
                    work.push_back(z->first);
                }
            } else {
                outside.push_back({e, q});
            }
        }
    }
    if (outside.empty()) return std::nullopt;
    return Copied{head, std::move(outside), handed_round};
}

// Whether `t` holds in every lane that is in block `at` with all of `facts`
// holding.
//
// Where that does not follow from the conditions as they stand, a joined lane
// mask is taken apart (copied_from), up to `depth` of them one inside the
// other:
// - `t` itself a joined mask's bit holds if every mask it can be a copy of
//   does;
// - with a joined mask's bit among the facts, `t` follows if it does with the
//   bit clear and with the bit set together with each mask it can be a copy
//   of.
//
// That needs the lane to have come through the join's block (it dominates
// `at`), and the masks to be built from lane bits that are not written again
// between the join and where the facts are taken: none whose writer is
// dominated by the join's block or by one of `through`, the blocks of the
// joins already taken apart.
bool implied(Ctx& c, size_t& steps, const Facts& facts, size_t at, const std::vector<size_t>& through, Bool t,
             size_t depth) {
    // (a question that takes too many steps is answered "not known")
    if (steps == 0) return false;
    --steps;
    Facts all = facts;
    all.push_back({t, false});
    if (!c.st.bools.meet_seen(all, c.seen)) return true;
    if (depth == 0) return false;
    {
        Atom atom;
        Bool lo = 0, hi = 0;
        if (c.st.bools.node(t, atom, lo, hi) && atom.kind == AtomKind::Phi && lo == structure::kFalse &&
            hi == structure::kTrue && c.mask(atom.a) == t) {
            const auto copied = copied_from(c, atom.a);
            if (copied && c.dominates(copied->head, at)) {
                std::vector<size_t> deeper = through;
                deeper.push_back(copied->head);
                bool every = true;
                for (const auto& [e, q] : copied->outside) {
                    every = !c.stale(e, deeper) && implied(c, steps, facts, at, deeper, e, depth - 1);
                    if (!every) break;
                }
                if (every) return true;
            }
        }
    }
    std::vector<Value> joins;
    for (const auto& f : facts)
        for (const Atom& a : c.st.bools.support(f.first))
            if (a.kind == AtomKind::Phi) joins.push_back(a.a);
    for (const Value x : joins) {
        const auto bit = c.mask(x);
        if (!bit) continue;
        const auto copied = copied_from(c, x);
        if (!copied || !c.dominates(copied->head, at)) continue;
        std::vector<size_t> deeper = through;
        deeper.push_back(copied->head);
        // (handed round a loop, the bit is as old as the loop's start: `t`
        // must not be built from bits written in the loop either)
        bool stale = false;
        for (const auto& [e, q] : copied->outside) {
            stale = c.stale(e, deeper);
            if (stale) break;
        }
        if (stale || (copied->handed_round && c.stale(t, deeper))) continue;
        const auto with = [&](const Facts& more, size_t where) {
            Facts f = facts;
            f.insert(f.end(), more.begin(), more.end());
            return implied(c, steps, f, where, deeper, t, depth - 1);
        };
        // (with the bit clear nothing new is known: only what already
        // followed)
        if (!with({{*bit, false}}, at)) continue;
        bool every = true;
        for (const auto& [e, q] : copied->outside) {
            every = with({{*bit, true}, {e, true}}, q);
            if (!every) break;
        }
        if (every) return true;
    }
    return false;
}

using Regions = std::vector<std::pair<size_t, std::vector<bool>>>;

struct Alike {
    std::unordered_set<Value> needed;
    std::set<Site> compares;
};

// The values a first-lane read of `w` (in block `at`) is made of, and the
// compares among them a select reads, if every lane of the console wave that
// gets to the read with `w` holds the same value; else none.
//
// What a lane holds is what the scalars made along the lane's own path. That
// is one value for the wave where every choice of path the values depend on
// is the whole wave's: no value is made under a per-lane branch (in its
// region) and used where lanes that did not take that path, or took it
// another number of times, stand too; and no join of them takes its value by
// an edge that a per-lane branch chose.
std::optional<Alike> alike_values(const Ctx& c, const Regions& regions, Value w, size_t at) {
    const ir::Program& p = c.p;
    // made in `d`, used in `u`: `d` in a per-lane region that `u` is not in
    const auto apart = [&](size_t d, size_t u) {
        for (const auto& [x, r] : regions)
            if (r[d] && !r[u]) return true;
        return false;
    };
    // a join some of whose ways in a per-lane branch chose
    const auto chosen = [&](size_t b) {
        for (const auto& [x, r] : regions) {
            if (r[b]) continue;
            for (const size_t q : p.blocks[b].preds)
                if (q == x || r[q]) return true;
        }
        return false;
    };
    const auto vectors = [&](size_t b, size_t i) {
        const ir::Inst& inst = p.blocks[b].insts[i];
        std::vector<Value> out;
        for (const Reg r : operands(p, inst)) {
            if (!ir::is_v(r)) continue;
            const Value v = inst.read(r);
            if (v != ir::kNone) out.push_back(v);
        }
        return out;
    };
    Alike out;
    std::set<std::pair<Value, size_t>> seen;
    std::vector<std::pair<Value, size_t>> work{{w, at}};
    while (!work.empty()) {
        const auto [v, u] = work.back();
        work.pop_back();
        if (!seen.insert({v, u}).second) continue;
        out.needed.insert(v);
        const Def* d = c.def_of(v);
        if (!d) continue;
        const size_t b = d->block;
        if (apart(b, u)) return std::nullopt;
        if (d->inst == NO_INST) {
            if (chosen(b)) return std::nullopt;
            for (const auto& phi : p.blocks[b].phis)
                if (phi.value == v) {
                    for (const Value a : phi.args) work.push_back({a, b});
                    break;
                }
        } else {
            const size_t i = d->inst;
            for (const Value a : vectors(b, i)) work.push_back({a, b});
            const auto k = kind(p.blocks[b].insts[i]);
            if (k && k->of == Kind::Select) {
                const Def* dm = c.def_of(k->m);
                if (dm && dm->inst != NO_INST) {
                    const size_t cb = dm->block, ci = dm->inst;
                    if (apart(cb, b)) return std::nullopt;
                    out.compares.insert({cb, ci});
                    for (const Value a : vectors(cb, ci)) work.push_back({a, cb});
                }
            }
        }
    }
    return out;
}

}  // namespace

bool partial(std::string_view name) {
    if (name.starts_with("v_pk_") || name.starts_with("v_cvt_pk")) return false;
    if (name.find("mixlo") != std::string_view::npos || name.find("mixhi") != std::string_view::npos) return true;
    // the first type in the name is the result's (v_cvt_f32_f16: 32 bits)
    size_t start = 0;
    while (start <= name.size()) {
        const size_t cut = std::min(name.find('_', start), name.size());
        const std::string_view t = name.substr(start, cut - start);
        bool digits = t.size() > 1;
        for (size_t k = 1; k < t.size() && digits; ++k) digits = t[k] >= '0' && t[k] <= '9';
        if (digits && (t[0] == 'f' || t[0] == 'i' || t[0] == 'u' || t[0] == 'b'))
            return t.ends_with("16") || t.ends_with('8');
        start = cut + 1;
    }
    return false;
}

std::vector<Reg> operands(const ir::Program& p, const ir::Inst& inst) {
    std::vector<Reg> regs = ir::operand_reads(inst, p.wave64, p.vgprs);
    const std::string_view name = inst.name;
    const bool accumulates = name.find("mac_") != std::string_view::npos ||
                             (name.starts_with("v_dot") && name.find("c_") != std::string_view::npos);
    if (accumulates && inst.fields.form == VICIOUS_GFX10_F_VALU && inst.fields.dst.kind == VICIOUS_GFX10_OP_VECTOR)
        regs.push_back(ir::V(inst.fields.dst.a));
    return regs;
}

Made find(const ir::Program& p, const structure::Structured& st, const std::vector<bool>& all) {
    const std::vector<size_t> order = ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(p.blocks.size(), SIZE_MAX);
    for (size_t n = 0; n < order.size(); ++n) index[order[n]] = n;
    Ctx c{p, st, {}, {}, {}, ir::idoms(p.blocks, order, index), {}};
    for (const auto& [v, b] : st.masks) c.masks.try_emplace(v, b);
    for (const auto& [v, edges] : st.phi_masks) c.phi_masks.try_emplace(v, &edges);
    std::unordered_set<Value> highs;
    for (const auto& h : st.highs) highs.insert(h.first);
    const auto is_mask = [&](Value v) { return c.masks.contains(v) || highs.contains(v); };
    const auto guard_of = [&](size_t b, size_t i) -> std::optional<Bool> {
        const Bool g = st.guards[b][i];
        if (g == structure::kNoBool) return std::nullopt;
        return g;
    };
    // where each value is written (program inputs: nowhere, before
    // everything); the VGPR values made of scalars, and the compares' answers
    // (by the mask's low dword)
    std::unordered_map<Value, Tag> tags, answers;
    for (const size_t b : order) {
        const auto& block = p.blocks[b];
        for (const auto& phi : block.phis) {
            c.def[phi.value] = Def{b, NO_INST};
            if (ir::is_v(phi.reg)) tags[phi.value] = Tag{};
        }
        for (size_t i = 0; i < block.insts.size(); ++i) {
            const ir::Inst& inst = block.insts[i];
            for (const auto& w : inst.writes) c.def[w.second] = Def{b, i};
            const auto g = guard_of(b, i);
            const Tag tag = g ? Tag::When(*g) : Tag{};
            if (const auto k = kind(inst)) {
                if (k->of == Kind::Compare)
                    answers[k->m] = tag;
                else
                    tags[k->w] = tag;
            }
        }
    }
    // whether the lane bits `t` is built from are all written before block
    // `b` is entered, every time it is (their writers dominate it)
    const auto settled = [&](Bool t, size_t b) {
        for (const Atom& a : st.bools.support(t))
            for (const Value v : atom_values(a)) {
                const Def* d = c.def_of(v);
                if (d && !(d->block != b && c.dominates(d->block, b))) return false;
            }
        return true;
    };
    // whether `t` holds in every lane that is in block `at` with all of
    // `facts` holding (asked again and again while the set settles: each
    // question is answered once)
    std::map<std::tuple<Facts, size_t, Bool>, bool> asked;
    const auto implies = [&](const Facts& facts, size_t at, Bool t) {
        auto key = std::tuple{facts, at, t};
        if (const auto it = asked.find(key); it != asked.end()) return it->second;
        size_t steps = STEPS;
        const bool r = implied(c, steps, facts, at, {}, t, DEPTH);
        asked.emplace(std::move(key), r);
        return r;
    };
    const auto held = [&](const Facts& facts, size_t at, const std::optional<Tag>& tag) {
        if (!tag) return false;
        if (tag->every) return true;
        return implies(facts, at, tag->when);
    };
    const auto tag_of = [&](const std::unordered_map<Value, Tag>& m, Value v) -> std::optional<Tag> {
        const auto it = m.find(v);
        if (it == m.end()) return std::nullopt;
        return it->second;
    };
    // The largest set that keeps itself: start from every candidate and take
    // out what fails, until nothing does. (A value carried around a loop is
    // made of scalars if what enters the loop is and what the loop makes of it
    // is.)
    for (;;) {
        bool changed = false;
        for (const size_t b : order) {
            const auto& block = p.blocks[b];
            for (const auto& phi : block.phis) {
                const auto old = tag_of(tags, phi.value);
                if (!old) continue;
                // The lanes that hold it over every edge: all of them, or those
                // of one condition the edges' own follow from (EXEC inside a
                // loop and the wider EXEC the loop was entered with).
                std::optional<std::vector<std::pair<Tag, size_t>>> args;
                {
                    std::vector<std::pair<Tag, size_t>> got;
                    bool ok = true;
                    for (size_t k = 0; k < phi.args.size() && ok; ++k) {
                        const auto t = tag_of(tags, phi.args[k]);
                        ok = t && k < block.preds.size();
                        if (ok) got.push_back({*t, block.preds[k]});
                    }
                    if (ok) args = std::move(got);
                }
                std::optional<Tag> tag;
                if (args) {
                    // (`extra`: what is known of a lane on each edge beyond what
                    // holds in the block the edge leaves)
                    const auto over = [&](const std::function<std::optional<Bool>(size_t)>& extra) {
                        for (size_t k = 0; k < args->size(); ++k) {
                            const auto& [t, q] = (*args)[k];
                            Facts facts{{st.reach[q], true}};
                            if (const auto e = extra(k)) facts.push_back({*e, true});
                            if (!held(facts, q, t)) return false;
                        }
                        return true;
                    };
                    if (over([](size_t) { return std::optional<Bool>{}; })) {
                        tag = Tag{};
                    } else {
                        for (const auto& [t, q] : *args) {
                            if (t.every) continue;
                            const Bool cond = t.when;
                            if (settled(cond, b) && over([&](size_t) { return std::optional<Bool>{cond}; })) {
                                tag = Tag::When(cond);
                                break;
                            }
                        }
                        if (!tag) {
                            // The lanes of EXEC as it is joined at this very
                            // block (a loop that narrows EXEC once it is
                            // entered): on each edge that is the mask the edge
                            // brings, and the join is written together with
                            // this one.
                            const ir::Phi* exec = nullptr;
                            for (const auto& x : block.phis)
                                if (x.reg == ir::S(EXEC)) {
                                    exec = &x;
                                    break;
                                }
                            const auto bit = exec ? c.mask(exec->value) : std::nullopt;
                            const auto pm = exec ? c.phi_masks.find(exec->value) : c.phi_masks.end();
                            if (bit && pm != c.phi_masks.end()) {
                                const std::vector<Bool>& edges = *pm->second;
                                Atom atom;
                                Bool lo = 0, hi = 0;
                                const bool bare = st.bools.node(*bit, atom, lo, hi) && atom.kind == AtomKind::Phi &&
                                                  atom.a == exec->value && atom.b == 0 && atom.c == 0 &&
                                                  lo == structure::kFalse && hi == structure::kTrue;
                                if (bare && edges.size() == args->size() &&
                                    over([&](size_t k) { return std::optional<Bool>{edges[k]}; }))
                                    tag = Tag::When(*bit);
                            }
                        }
                    }
                }
                if (tag != old) {
                    changed = true;
                    if (tag)
                        tags[phi.value] = *tag;
                    else
                        tags.erase(phi.value);
                }
            }
            for (size_t i = 0; i < block.insts.size(); ++i) {
                const ir::Inst& inst = block.insts[i];
                const auto k = kind(inst);
                if (!k) continue;
                const bool there = k->of == Kind::Compare ? answers.contains(k->m) : tags.contains(k->w);
                if (!there) continue;
                Facts facts{{st.reach[b], true}};
                if (const auto g = guard_of(b, i)) facts.push_back({*g, true});
                const auto mask = select_mask(inst);
                bool ok = true;
                for (const Reg reg : operands(p, inst)) {
                    if (ir::is_s(reg)) {
                        const uint8_t code = ir::number(reg);
                        // (every vector instruction reads EXEC; kind() takes
                        // none that names it)
                        if (code == EXEC || code == EXEC + 1) continue;
                        if (mask && (code == *mask || code == *mask + 1)) continue;
                        const Value x = inst.read(reg);
                        ok = x == ir::kNone || !is_mask(x);
                    } else if (ir::is_v(reg)) {
                        const Value x = inst.read(reg);
                        ok = held(facts, b, x == ir::kNone ? std::nullopt : tag_of(tags, x));
                    } else {
                        ok = false;
                    }
                    if (!ok) break;
                }
                // a select: the lanes that run it ran the compare, whose
                // answer is one for the wave
                if (k->of == Kind::Select) ok = ok && held(facts, b, tag_of(answers, k->m));
                if (!ok) {
                    if (k->of == Kind::Compare)
                        answers.erase(k->m);
                    else
                        tags.erase(k->w);
                    changed = true;
                }
            }
        }
        if (!changed) break;
    }
    // The reads.
    Made made;
    const auto regions = lane_regions(st);
    if (!regions) return made;
    for (const size_t b : order) {
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            const ir::Inst& inst = p.blocks[b].insts[i];
            if (inst.name != "v_readfirstlane_b32") continue;
            const auto& v = inst.fields;
            if (v.form != VICIOUS_GFX10_F_VALU || v.list_len == 0 || v.list[0].kind != VICIOUS_GFX10_OP_VECTOR)
                continue;
            const Value w = inst.read(ir::V(v.list[0].a));
            if (w == ir::kNone) continue;
            const auto guard = guard_of(b, i);
            Facts facts{{st.reach[b], true}};
            if (guard) facts.push_back({*guard, true});
            // a lane of EXEC here ran the instruction that made the value
            if (!held(facts, b, tag_of(tags, w))) continue;
            // and there is one. Where only some lanes stand the halves do not
            // meet and each would answer for itself, one with no lane in EXEC
            // with a number none of its lanes made; a loop that ends on it
            // would keep that half walking. There every half is given what
            // the scalars make, which is the read's answer whenever any lane
            // of the console wave is in EXEC.
            if (guard && (b >= all.size() || all[b])) {
                bool some_lane = false;
                for (const size_t q : st.wide) {
                    const auto& ex = st.exits[q];
                    if (ex.kind != ir::ExitKind::Branch) continue;
                    if (q >= st.wave_any.size() || st.wave_any[q] < 0) continue;
                    const bool any = st.wave_any[q] != 0;
                    // the edge the wave only takes with some lane for it
                    // (`when` holding in one, or failing in one)
                    const size_t s = any ? ex.taken : ex.not_taken;
                    const auto& preds = p.blocks[s].preds;
                    if (ex.taken != ex.not_taken && preds.size() == 1 && preds[0] == q && c.dominates(s, b) &&
                        implies(Facts{{ex.when, any}, {st.reach[b], true}}, b, *guard)) {
                        some_lane = true;
                        break;
                    }
                }
                if (!some_lane) continue;
            }
            // What the read is made of, and whether every lane of the console
            // wave that holds it holds the same.
            if (auto found = alike_values(c, *regions, w, b)) {
                made.reads.insert({b, i});
                made.needed.insert(found->needed.begin(), found->needed.end());
                made.compares.insert(found->compares.begin(), found->compares.end());
            }
        }
    }
    return made;
}

}  // namespace vicious::shader::emit::made
