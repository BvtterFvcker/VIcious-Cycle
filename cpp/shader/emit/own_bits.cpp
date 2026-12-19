// Wave ORs that only steer a loop over each lane's own bits (own_bits.h).
#include "shader/emit/own_bits.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "shader/emit/lower.h"
#include "shader/emit/wave.h"
#include "shader/gfx10/isa.h"

namespace vicious::shader::emit::own_bits {
namespace {

using ir::Reg;
using ir::Value;
using structure::Atom;
using structure::AtomKind;
using structure::Bool;
using Operand = gfx10::Operand;
using Site = std::pair<size_t, size_t>;
using Why = const char*;

constexpr uint8_t EXEC = gfx10::kExec;

constexpr Why USED = "a wave OR used as data";
constexpr Why NO_LOOP = "a wave OR that steers no loop over its bits";
constexpr Why SHAPE = "a loop over a wave OR's bits of another shape";
constexpr Why TEST = "a loop over a wave OR's bits whose lanes do not test their own bit";
constexpr Why LEAVES = "a value of a round over a wave OR's bits that outlives the round";
constexpr Why EFFECT = "an effect in a loop over a wave OR's bits outside the lanes' own bits";
constexpr Why CROSS = "a cross-lane step in a loop over a wave OR's bits outside the lanes' own bits";
constexpr Why EXIT = "a loop over a wave OR's bits left another way";
constexpr Why STALE = "a lane's own-bit test used outside its round";
constexpr Why MASK = "a wave OR over a mask a running lane may be outside";

// A reader of a value: instruction (block, index) or join (block, phi).
struct User {
    bool phi = false;
    size_t b = 0, k = 0;
};

// A source: a value, a constant, or anything else.
struct Arg {
    enum Kind : uint8_t { Val, K, Other };
    Kind kind = Other;
    uint32_t x = 0;  // Val: the value; K: the constant
    bool operator==(const Arg&) const = default;
    static Arg val(Value v) { return Arg{Val, v}; }
    static Arg k(uint32_t c) { return Arg{K, c}; }
};

bool exec_reg(Reg r) { return ir::is_s(r) && (ir::number(r) == EXEC || ir::number(r) == EXEC + 1); }

// The values instruction `i` of block `b` uses: what its operands read,
// without EXEC (lane masks are followed as booleans) and without the old
// value of a VGPR it writes, which only lanes outside a guard keep.
std::vector<Value> used(const ir::Program& p, const structure::Structured& st, size_t b, size_t i) {
    const ir::Inst& inst = p.blocks[b].insts[i];
    const std::vector<Reg> ops = ir::operand_reads(inst, p.wave64, p.vgprs);
    const bool guarded = st.guards[b][i] != structure::kNoBool;
    std::vector<Value> out;
    for (const auto& [r, v] : inst.reads) {
        bool keep;
        if (exec_reg(r))
            keep = false;
        else if (ir::is_v(r))
            keep = std::find(ops.begin(), ops.end(), r) != ops.end() || guarded;
        else
            keep = true;
        if (keep) out.push_back(v);
    }
    return out;
}

Value value(const ir::Inst& inst, const Operand& op) {
    if (op.kind == VICIOUS_GFX10_OP_SCALAR && op.a != gfx10::kNull) return inst.read(ir::S(op.a));
    if (op.kind == VICIOUS_GFX10_OP_VECTOR) return inst.read(ir::V(op.a));
    return ir::kNone;
}

// The sources of a scalar or unmodified vector operation.
std::vector<Arg> args(const ir::Inst& inst) {
    const auto& f = inst.fields;
    const bool sources = f.form == VICIOUS_GFX10_F_SOP ||
                         (f.form == VICIOUS_GFX10_F_VALU && f.dpp == VICIOUS_GFX10_DPP_NONE && !f.has_sdwa &&
                          f.abs == 0 && f.neg == 0 && !f.clamp && f.omod == 0);
    std::vector<Arg> out;
    if (!sources) return out;
    for (uint32_t s = 0; s < f.list_len; ++s) {
        const Operand& o = f.list[s];
        const Value v = value(inst, o);
        if (v != ir::kNone) {
            out.push_back(Arg::val(v));
        } else if (o.kind == VICIOUS_GFX10_OP_CONST) {
            const auto c = resource::inline_constant(o.a);
            out.push_back(c ? Arg::k(*c) : Arg{});
        } else if (o.kind == VICIOUS_GFX10_OP_LITERAL) {
            out.push_back(Arg::k(o.value));
        } else {
            out.push_back(Arg{});
        }
    }
    return out;
}

// The other source of a two-source operation that reads `a`.
std::optional<Arg> other(const ir::Inst& inst, Value a) {
    const auto s = args(inst);
    if (s.size() != 2) return std::nullopt;
    if (s[0].kind == Arg::Val && s[0].x == a) return s[1];
    if (s[1].kind == Arg::Val && s[1].x == a) return s[0];
    return std::nullopt;
}

// The scalar (not SCC) or vector dword an instruction writes, if it writes
// one.
std::optional<Value> result(const ir::Inst& inst) {
    std::optional<Value> out;
    size_t n = 0;
    for (const auto& w : inst.writes)
        if (w.first != ir::kScc) {
            if (n++ == 0) out = w.second;
        }
    if (n != 1) return std::nullopt;
    return out;
}

// The same test as the lowering's own `effect`, and the messages a program
// sends.
bool effect(const ir::Inst& inst) {
    const std::string_view name = inst.name;
    const auto form = inst.fields.form;
    return form == VICIOUS_GFX10_F_EXP || (form == VICIOUS_GFX10_F_FLAT && !name.starts_with("global_load_")) ||
           name.find("store") != std::string_view::npos || name.find("atomic") != std::string_view::npos ||
           (form == VICIOUS_GFX10_F_DS && !(name.starts_with("ds_read") || name.starts_with("ds_swizzle") ||
                                            name.find("permute") != std::string_view::npos)) ||
           name == "s_barrier" || name == "s_sendmsg" || name == "s_sendmsghalt";
}

bool is_compare_zero(std::string_view name) {
    return name == "s_cmp_eq_u32" || name == "s_cmp_lg_u32" || name == "s_cmp_eq_i32" || name == "s_cmp_lg_i32";
}

bool contains(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

template <class T>
bool has(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

Atom lane_atom(Value v) { return Atom{AtomKind::Lane, v, 0, 0}; }
Atom phi_atom(Value v) { return Atom{AtomKind::Phi, v, 0, 0}; }

// Where and why a wave OR is not such a loop, or the VGPR values its loop
// keeps alike.
struct Found {
    std::vector<Value> alike;
    size_t at = 0;
    Why why = nullptr;
};

Found refused(size_t at, Why why) { return Found{{}, at, why}; }

class Ctx {
public:
    Ctx(const ir::Program& p, const structure::Structured& st) : p(p), st(st), ix(st) {
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            const auto& block = p.blocks[b];
            for (size_t k = 0; k < block.phis.size(); ++k)
                for (const Value a : block.phis[k].args) users[a].push_back(User{true, b, k});
            for (size_t i = 0; i < block.insts.size(); ++i) {
                for (const Value v : used(p, st, b, i)) {
                    users[v].push_back(User{false, b, i});
                    live.insert(v);
                }
                for (const auto& w : block.insts[i].writes) def[w.second] = {b, i};
            }
        }
        // through joins
        bool changed = true;
        while (changed) {
            changed = false;
            for (const auto& block : p.blocks)
                for (const auto& phi : block.phis)
                    if (live.contains(phi.value))
                        for (const Value a : phi.args) changed |= live.insert(a).second;
        }
        const auto order = ir::reverse_postorder(p.blocks);
        std::vector<size_t> index(p.blocks.size(), SIZE_MAX);
        for (size_t n = 0; n < order.size(); ++n) index[order[n]] = n;
        idom = ir::idoms(p.blocks, order, index);
        for (size_t b = 0; b < p.blocks.size(); ++b) sections.push_back(wave::sections(p, b));
    }

    const ir::Program& p;
    const structure::Structured& st;
    const StIndex ix;
    std::unordered_map<Value, std::vector<User>> users;
    // The instruction writing each value.
    std::unordered_map<Value, Site> def;
    // Values an instruction reads, directly or through joins.
    std::unordered_set<Value> live;
    std::vector<size_t> idom;
    std::vector<std::map<size_t, wave::Section>> sections;

    const ir::Inst& inst(Site u) const { return p.blocks[u.first].insts[u.second]; }
    size_t at(Site u) const { return inst(u).machine.offset; }

    // Whether block `a` dominates block `b`.
    bool dominates(size_t a, size_t b) const {
        for (;;) {
            if (a == b) return true;
            const size_t d = b < idom.size() ? idom[b] : SIZE_MAX;
            if (d == b || d == SIZE_MAX) return false;
            b = d;
        }
    }

    const std::vector<User>* users_of(Value v) const {
        const auto it = users.find(v);
        return it == users.end() ? nullptr : &it->second;
    }

    std::vector<Site> readers(Value v) const {
        std::vector<Site> out;
        if (const auto* us = users_of(v))
            for (const User& u : *us)
                if (!u.phi) out.push_back({u.b, u.k});
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

    // The joins reading `v` whose value something reads.
    std::vector<Site> joins(Value v) const {
        std::vector<Site> out;
        if (const auto* us = users_of(v))
            for (const User& u : *us)
                if (u.phi && live.contains(p.blocks[u.b].phis[u.k].value)) out.push_back({u.b, u.k});
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

    // The loop of header `h`: the blocks that reach one of its back edges
    // without passing it.
    std::vector<bool> natural_loop(size_t h) const {
        std::vector<bool> inside(p.blocks.size(), false);
        std::vector<size_t> work;
        for (const size_t q : p.blocks[h].preds)
            if (dominates(h, q)) work.push_back(q);
        if (work.empty()) return inside;
        inside[h] = true;
        while (!work.empty()) {
            const size_t b = work.back();
            work.pop_back();
            if (inside[b]) continue;
            inside[b] = true;
            for (const size_t q : p.blocks[b].preds) work.push_back(q);
        }
        return inside;
    }

    // Whether `b` holds only in lanes where `a` does.
    bool implied(Bool b, const Atom& a, std::unordered_map<Bool, bool>& memo) const {
        if (b == structure::kFalse) return true;
        if (const auto it = memo.find(b); it != memo.end()) return it->second;
        Atom x;
        Bool lo = 0, hi = 0;
        bool r;
        if (!st.bools.node(b, x, lo, hi))
            r = false;
        else if (x == a)
            r = lo == structure::kFalse;
        else
            r = implied(lo, a, memo) && implied(hi, a, memo);
        memo[b] = r;
        return r;
    }

    struct Branch {
        Site u;
        size_t set, clear;
    };

    // The conditional branch reading `scc`, as (its place, the block it goes
    // to when SCC is set, the other one).
    std::optional<Branch> branch(Value scc) const {
        const auto rs = readers(scc);
        if (rs.size() != 1) return std::nullopt;
        const Site u = rs[0];
        const ir::Block& block = p.blocks[u.first];
        if (block.exit.kind != ir::ExitKind::Branch) return std::nullopt;
        if (u.second + 1 != block.insts.size()) return std::nullopt;
        const std::string_view name = inst(u).name;
        if (name == "s_cbranch_scc1") return Branch{u, block.exit.a, block.exit.b};
        if (name == "s_cbranch_scc0") return Branch{u, block.exit.b, block.exit.a};
        return std::nullopt;
    }

    Found site(size_t sb, Value t, Value x, Value mask) const;
};

// One wave OR `t` of `x` over the lanes of `mask`, left by a section of block
// `sb`: the VGPR values its loop keeps alike, or where and why it is not
// such a loop.
Found Ctx::site(size_t sb, Value t, Value x, Value mask) const {
    const size_t n = p.blocks.size();
    const size_t here = p.blocks[sb].offset;
    // every lane that runs the section is one of the lanes ORed
    const auto mbi = ix.masks.find(mask);
    if (mbi == ix.masks.end()) return refused(here, MASK);
    const Bool mb = mbi->second;
    if (st.bools.meet({{st.reach[sb], true}, {mb, false}})) return refused(here, MASK);
    // ---- the bits still to visit, and the loop's own steps ----
    std::unordered_set<Value> rem{t};
    std::set<Site> pattern;
    std::vector<Value> alike;
    // an unguarded copy
    const auto copy = [&](Site u) -> std::optional<Value> {
        const ir::Inst& i = inst(u);
        if ((i.name == "v_mov_b32" || i.name == "s_mov_b32") && args(i).size() == 1 &&
            st.guards[u.first][u.second] == structure::kNoBool)
            return result(i);
        return std::nullopt;
    };
    std::vector<Value> init{t};
    // (SCC, whether it is set when the OR is empty)
    std::optional<std::pair<Value, bool>> zero;
    for (const Site u : readers(t)) {
        const ir::Inst& i = inst(u);
        const std::string_view name = i.name;
        const Value scc = i.write(ir::kScc);
        if (is_compare_zero(name) && other(i, t) == Arg::k(0) && !zero && scc != ir::kNone) {
            zero = std::pair{scc, contains(name, "_eq_")};
            rem.insert(scc);
        } else if (const auto w = copy(u)) {
            init.push_back(*w);
            rem.insert(*w);
            if (ir::is_v(i.writes[0].first)) alike.push_back(*w);
        } else {
            return refused(at(u), USED);
        }
        pattern.insert(u);
    }
    // the loop's join of them
    std::optional<Site> join;
    for (const Value v : init) {
        if (v != t) {
            const auto rs = readers(v);
            if (!rs.empty()) return refused(at(rs[0]), USED);
        }
        for (const Site j : joins(v)) {
            if (join && *join != j) return refused(p.blocks[j.first].offset, USED);
            join = j;
        }
    }
    if (!join) return refused(here, NO_LOOP);
    const auto [h, k] = *join;
    const ir::Phi& phi = p.blocks[h].phis[k];
    const Value r = phi.value;
    rem.insert(r);
    const size_t head = p.blocks[h].offset;
    const std::vector<bool> lp = natural_loop(h);
    if (!lp[h] || lp[sb]) return refused(head, NO_LOOP);
    // the set as a scalar: the first lane's copy of it
    Value cur = r;
    if (ir::is_v(phi.reg)) {
        alike.push_back(r);
        const auto rs = readers(r);
        if (rs.size() != 1) return refused(head, USED);
        const Site u = rs[0];
        const ir::Inst& i = inst(u);
        if (i.name != "v_readfirstlane_b32" || args(i).size() != 1 || !lp[u.first]) return refused(at(u), USED);
        pattern.insert(u);
        const auto c = result(i);
        if (!c) return refused(at(u), SHAPE);
        if (!joins(r).empty()) return refused(head, USED);
        cur = *c;
    }
    rem.insert(cur);
    // its lowest bit, the set without it, the tests for "that was the last"
    std::optional<Value> idx;
    std::optional<std::pair<Value, Value>> next;
    // (SCC, whether it is set while bits remain)
    std::vector<std::pair<Value, bool>> more;
    std::vector<Value> bits;
    for (const Site u : readers(cur)) {
        const ir::Inst& i = inst(u);
        const std::string_view name = i.name;
        if (!lp[u.first]) return refused(at(u), USED);
        const auto a = args(i);
        if (name == "s_ff1_i32_b32" && a.size() == 1 && a[0].kind == Arg::Val && !idx) {
            idx = result(i);
        } else if ((name == "s_xor_b32" ||
                    (name == "s_andn2_b32" && a.size() == 2 && a[0].kind == Arg::Val && a[1].kind == Arg::Val)) &&
                   !next) {
            Value bit;
            if (name == "s_andn2_b32" && a[0].x == cur && a[1].x != cur) {
                bit = a[1].x;
            } else if (name == "s_xor_b32") {
                const auto o = other(i, cur);
                if (!o || o->kind != Arg::Val || o->x == cur) return refused(at(u), USED);
                bit = o->x;
            } else {
                return refused(at(u), USED);
            }
            const auto w = result(i);
            if (!w) return refused(at(u), SHAPE);
            next = std::pair{*w, bit};
            bits.push_back(bit);
            const Value scc = i.write(ir::kScc);
            if (scc != ir::kNone) {
                more.push_back({scc, true});
                rem.insert(scc);
            }
        } else if (is_compare_zero(name)) {
            const auto o = other(i, cur);
            const Value scc = i.write(ir::kScc);
            if (!o || o->kind != Arg::Val || scc == ir::kNone) return refused(at(u), USED);
            bits.push_back(o->x);
            more.push_back({scc, contains(name, "_lg_")});
            rem.insert(scc);
        } else {
            return refused(at(u), USED);
        }
        pattern.insert(u);
    }
    if (cur != r && !joins(cur).empty()) return refused(head, USED);
    if (!idx || !next) return refused(head, SHAPE);
    const auto [nx, bit] = *next;
    for (const Value b : bits)
        if (b != bit) return refused(head, SHAPE);
    // the bit: 1 shifted by the lowest set bit's number (a shift takes five
    // bits of it)
    const auto made = [&](Value v) -> std::optional<Site> {
        const auto it = def.find(v);
        if (it == def.end()) return std::nullopt;
        return it->second;
    };
    std::optional<Value> shifted;
    if (const auto u = made(bit); u && inst(*u).name == "s_lshl_b32" && lp[u->first]) {
        const auto a = args(inst(*u));
        if (a.size() == 2 && a[0] == Arg::k(1) && a[1].kind == Arg::Val) shifted = a[1].x;
    }
    bool by_idx = false;
    if (shifted) {
        by_idx = *shifted == *idx;
        if (!by_idx) {
            const auto u = made(*shifted);
            by_idx = u && inst(*u).name == "s_and_b32" && other(inst(*u), *idx) == Arg::k(31);
        }
    }
    if (!by_idx) return refused(head, SHAPE);
    // the set less the bit: back into the join, or tested for empty
    rem.insert(nx);
    std::vector<Value> nexts{nx};
    for (const Site u : readers(nx)) {
        const ir::Inst& i = inst(u);
        const std::string_view name = i.name;
        const Value scc = i.write(ir::kScc);
        if (is_compare_zero(name) && other(i, nx) == Arg::k(0) && scc != ir::kNone) {
            more.push_back({scc, contains(name, "_lg_")});
            rem.insert(scc);
        } else if (const auto w = copy(u)) {
            nexts.push_back(*w);
            rem.insert(*w);
            if (ir::is_v(i.writes[0].first)) alike.push_back(*w);
        } else {
            return refused(at(u), USED);
        }
        pattern.insert(u);
    }
    for (const Value v : nexts) {
        if (v != nx) {
            const auto rs = readers(v);
            if (!rs.empty()) return refused(at(rs[0]), USED);
        }
        for (const Site j : joins(v))
            if (j != Site{h, k}) return refused(head, USED);
    }
    {
        const auto& preds = p.blocks[h].preds;
        for (size_t e = 0; e < preds.size() && e < phi.args.size(); ++e) {
            const bool ok = lp[preds[e]] ? has(nexts, phi.args[e]) : has(init, phi.args[e]);
            if (!ok) return refused(head, SHAPE);
        }
    }
    // the loop goes on while bits remain and is left when none does
    std::unordered_set<size_t> leaves;
    for (const auto& [scc, set_while_more] : more) {
        if (!joins(scc).empty()) return refused(head, USED);
        if (readers(scc).empty()) continue;
        const auto br = branch(scc);
        if (!br) return refused(head, USED);
        const size_t on = set_while_more ? br->set : br->clear;
        const size_t out = set_while_more ? br->clear : br->set;
        if (!lp[br->u.first] || !lp[on] || lp[out]) return refused(at(br->u), SHAPE);
        leaves.insert(br->u.first);
        pattern.insert(br->u);
    }
    if (leaves.empty()) return refused(head, SHAPE);
    // "no bit at all" skips the loop; what lies between that test and the
    // loop runs only when there is one
    std::vector<bool> pre(n, false);
    if (zero) {
        const auto [scc, set_when_empty] = *zero;
        if (!joins(scc).empty()) return refused(here, USED);
        if (!readers(scc).empty()) {
            const auto br = branch(scc);
            if (!br) return refused(here, USED);
            const size_t none = set_when_empty ? br->set : br->clear;
            const size_t some = set_when_empty ? br->clear : br->set;
            if (none == some || lp[br->u.first]) return refused(at(br->u), SHAPE);
            if (some != h) {
                const auto& sp = p.blocks[some].preds;
                if (!(sp.size() == 1 && sp[0] == br->u.first) || !dominates(some, h))
                    return refused(at(br->u), SHAPE);
                for (size_t b = 0; b < n; ++b) pre[b] = dominates(some, b) && !dominates(h, b);
                for (size_t b = 0; b < n; ++b) {
                    if (!pre[b]) continue;
                    const ir::Exit& e = p.blocks[b].exit;
                    bool inside = e.kind != ir::ExitKind::End && e.kind != ir::ExitKind::Indirect;
                    if (inside)
                        for (const size_t s : e.successors()) inside = inside && (pre[s] || s == h);
                    if (!inside) return refused(p.blocks[b].offset, SHAPE);
                }
            }
            pattern.insert(br->u);
        }
    }
    // ---- the lane's test of its own bit ----
    // (the atom of the compare, its block, its index)
    struct Test {
        Atom atom;
        size_t b, i;
    };
    std::vector<Test> tests;
    for (const Site u : readers(bit)) {
        const ir::Inst& i = inst(u);
        if (i.name != "v_and_b32" || other(i, bit) != Arg::val(x) ||
            st.guards[u.first][u.second] != structure::kNoBool)
            continue;
        const auto y = result(i);
        if (!y) continue;
        for (const Site c : readers(*y)) {
            const ir::Inst& ci = inst(c);
            const std::string_view cn = ci.name;
            const bool ne = cn == "v_cmp_ne_u32" || cn == "v_cmpx_ne_u32" || cn == "v_cmp_lg_u32" ||
                            cn == "v_cmpx_lg_u32" || cn == "v_cmp_ne_i32" || cn == "v_cmpx_ne_i32" ||
                            cn == "v_cmp_lg_i32" || cn == "v_cmpx_lg_i32";
            if (ne && other(ci, *y) == Arg::k(0) && lp[c.first])
                for (const auto& w : ci.writes) tests.push_back(Test{lane_atom(w.second), c.first, c.second});
        }
    }
    if (tests.empty()) return refused(head, TEST);
    std::vector<std::unordered_map<Bool, bool>> memo(tests.size());
    // what a lane only reaches with its own bit set, in the round of that test
    std::vector<bool> body_block(n, false);
    for (size_t b = 0; b < n; ++b) {
        if (!lp[b]) continue;
        bool body = false;
        for (size_t j = 0; j < tests.size() && !body; ++j)
            body = b != tests[j].b && dominates(tests[j].b, b) && implied(st.reach[b], tests[j].atom, memo[j]);
        body_block[b] = body;
    }
    const auto body_inst = [&](size_t b, size_t i) {
        if (body_block[b]) return true;
        if (!lp[b]) return false;
        const Bool g = st.guards[b][i];
        if (g == structure::kNoBool) return false;
        for (size_t j = 0; j < tests.size(); ++j) {
            const Test& tj = tests[j];
            if (((b == tj.b && i > tj.i) || (b != tj.b && dominates(tj.b, b))) && implied(g, tj.atom, memo[j]))
                return true;
        }
        return false;
    };
    // ---- a round outside the body leaves nothing behind ----
    for (size_t b = 0; b < n; ++b) {
        if (!lp[b] && !pre[b]) continue;
        const auto& insts = p.blocks[b].insts;
        for (size_t i = 0; i < insts.size(); ++i) {
            if (lp[b] && body_inst(b, i)) continue;
            const Site u{b, i};
            const ir::Inst& in = insts[i];
            for (const auto& [reg, w] : in.writes) {
                if (rem.contains(w) || ix.is_mask(w) || exec_reg(reg)) continue;
                if (const auto* us = users_of(w))
                    for (const User& user : *us) {
                        const bool stays = user.phi ? (body_block[user.b] ||
                                                       !live.contains(p.blocks[user.b].phis[user.k].value))
                                                    : (lp[user.b] || pre[user.b]);
                        if (!stays) return refused(at(u), LEAVES);
                    }
            }
            if (pattern.contains(u)) continue;
            if (effect(in)) return refused(at(u), EFFECT);
            const std::string_view name = in.name;
            bool cross = name.starts_with("ds_swizzle") || contains(name, "permute") || name.starts_with("v_mbcnt") ||
                         contains(name, "lane") ||
                         (in.fields.form == VICIOUS_GFX10_F_VALU && in.fields.dpp != VICIOUS_GFX10_DPP_NONE) ||
                         reads_mask_as_data(ix, in);
            if (!cross)
                for (const auto& [s, sec] : sections[b])
                    if (i >= s && i <= sec.end) {
                        cross = true;
                        break;
                    }
            if (cross) return refused(at(u), CROSS);
            for (const Value v : used(p, st, b, i))
                if (rem.contains(v)) return refused(at(u), USED);
        }
        // left only by "no bits left"; the body may leave it as it likes
        if (lp[b] && !body_block[b]) {
            const ir::Exit& e = p.blocks[b].exit;
            bool ok = e.kind != ir::ExitKind::End && e.kind != ir::ExitKind::Indirect;
            if (ok && !leaves.contains(b))
                for (const size_t s : e.successors()) ok = ok && lp[s];
            if (!ok) return refused(p.blocks[b].offset, EXIT);
        }
    }
    // ---- no mask that depends on the test outlives its round ----
    std::unordered_set<Atom, structure::AtomHash> dep;
    for (const Test& tj : tests) dep.insert(tj.atom);
    const auto depends = [&](Bool e) {
        for (const Atom& a : st.bools.support(e))
            if (dep.contains(a)) return true;
        return false;
    };
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& [id, edges] : st.phi_masks) {
            if (dep.contains(phi_atom(id))) continue;
            bool any = false;
            for (const Bool e : edges) any = any || depends(e);
            if (any) {
                dep.insert(phi_atom(id));
                changed = true;
            }
        }
    }
    std::unordered_map<Bool, bool> seen;
    const auto tainted = [&](Bool b) {
        if (const auto it = seen.find(b); it != seen.end()) return it->second;
        const bool r = depends(b);
        seen[b] = r;
        return r;
    };
    for (size_t b = 0; b < n; ++b) {
        if (lp[b]) {
            bool after = false;
            for (const Test& tj : tests) after = after || dominates(tj.b, b);
            if (after) continue;
        }
        bool stale = false;
        for (const Bool g : st.guards[b])
            if (g != structure::kNoBool && tainted(g)) {
                stale = true;
                break;
            }
        if (!stale && st.exits[b].kind == ir::ExitKind::Branch) stale = tainted(st.exits[b].when);
        if (stale) return refused(p.blocks[b].offset, STALE);
    }
    for (const auto& [v, m] : st.masks) {
        if (!tainted(m)) continue;
        if (const auto* us = users_of(v))
            for (const User& user : *us) {
                const bool outside =
                    user.phi ? (!lp[user.b] && live.contains(p.blocks[user.b].phis[user.k].value)) : !lp[user.b];
                if (outside) return refused(head, STALE);
            }
    }
    return Found{std::move(alike), 0, nullptr};
}

}  // namespace

OwnBits find(const ir::Program& p, const structure::Structured& st) {
    OwnBits out;
    std::optional<Ctx> ctx;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const auto sections = wave::sections(p, b);
        for (const auto& [s, sec] : sections) {
            std::vector<std::pair<Value, wave::Shape>> left(sec.shapes.begin(), sec.shapes.end());
            std::sort(left.begin(), left.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
            for (const auto& [t, shape] : left) {
                if (shape.kind != wave::Shape::Active || shape.op != wave::Op::Or || shape.k != 0) continue;
                if (!ctx) ctx.emplace(p, st);
                // (values only the section itself reads are not results)
                const auto* us = ctx->users_of(t);
                bool outside = false;
                if (us)
                    for (const User& u : *us)
                        outside = outside || u.phi || u.b != b || !(u.k > s && u.k < sec.end);
                if (!outside) continue;
                const Found found = ctx->site(b, t, shape.a, shape.b);
                if (found.why) continue;
                out.totals.insert(t);
                out.alike.insert(found.alike.begin(), found.alike.end());
            }
        }
    }
    return out;
}

}  // namespace vicious::shader::emit::own_bits
