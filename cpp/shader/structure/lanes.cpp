// The structurisation's pass: lane masks, branch conditions and what each
// lane knows on entering each block.
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "shader/structure/structure.h"

namespace vicious::shader::structure {

namespace {

using ir::Block;
using ir::ExitKind;
using ir::Inst;
using ir::kExec;
using ir::kNone;
using ir::kScc;
using ir::kVcc;
using ir::Operand;
using ir::Program;
using ir::Reg;
using ir::S;

// A lane mask by the values of its low and high dword (both the low one in
// wave32).
using Key = std::pair<Value, Value>;
constexpr Key kNoKey{kNone, kNone};

struct KeyHash {
    size_t operator()(const Key& k) const {
        uint64_t h = (uint64_t(k.first) << 32 | k.second) * 0x9E3779B97F4A7C15ull;
        return size_t(h ^ (h >> 31));
    }
};
template <class V>
using KeyMap = std::unordered_map<Key, V, KeyHash>;
using Site = std::pair<size_t, size_t>;

constexpr size_t kMax = SIZE_MAX;
constexpr size_t kMaxRounds = 256;
const ir::Error kTooLarge = ir::isa(0, "lane conditions too large");

Atom atom_of(AtomKind kind, Value a, Value b = 0, uint64_t c = 0) { return Atom{kind, a, b, c}; }

// A mask join taken as `value` in every lane that reaches `block`.
struct Join {
    size_t block;
    Value id;  // the phi value naming the join
    bool value;
    bool derived;
    std::vector<Key> args;
};

// A mask join represented as a Phi atom, resolved once every block has been
// visited.
struct PhiJoin {
    size_t block;
    Value id;
    bool derived;
    std::vector<Key> args;
};

struct SopMasks {
    Key dst = kNoKey;
    Bool dst_mask = kNoBool;
    Key exec = kNoKey;
    Bool exec_mask = kNoBool;
    bool derived = false;  // some operand derives from EXEC or a VALU result
    Bool scc = kNoBool;    // for branches: SCC ("result is not zero") per lane
    bool has_dst() const { return dst_mask != kNoBool; }
    bool has_exec() const { return exec_mask != kNoBool; }
};

// An optional (mask, derived) pair.
struct Masked {
    bool ok = false;
    Bool mask = kFalse;
    bool derived = false;
};

struct Lanes {
    const Program& p;
    std::vector<size_t> order;
    std::vector<size_t> index;
    // Per block, in predecessor order: (block, over its taken edge).
    std::vector<std::vector<std::pair<size_t, bool>>> incoming;
    std::unordered_map<Value, Site> defs;
    std::unordered_map<Value, Site> phis;
    std::unordered_set<Value> unresolved;
    std::unordered_set<Value> derived_phis;
    Bools b;
    KeyMap<Bool> masks;
    KeyMap<Bool> other;
    std::vector<Key> seen;
    std::unordered_map<Value, Bool> scc_lane;
    std::vector<Join> joins;
    std::vector<PhiJoin> phi_joins;
    std::unordered_set<Value> phi_join_ids;
    std::vector<Bool> first;
    std::vector<Bool> when;  // kNoBool: none
    std::unordered_set<Value> active;
    std::unordered_set<size_t> wide;
    std::unordered_set<Value> scc_every;
    std::vector<int8_t> wave_any;
    std::vector<Bool> left;  // kNoBool: none
    std::unordered_set<Value> quad_sources;
    std::unordered_map<Value, Bool> scc_quad;
    std::unordered_map<Value, Bool> quad_of;  // by the live mask a kill leaves: some lane of the quad is in it

    explicit Lanes(const Program& program) : p(program) {}

    bool init(bool live_quads, ir::Error& error) {
        const auto& blocks = p.blocks;
        order = ir::reverse_postorder(blocks);
        index.assign(blocks.size(), kMax);
        for (size_t i = 0; i < order.size(); ++i) index[order[i]] = i;
        // build splits irreducible loops; checked again because everything
        // here assumes a reducible graph.
        if (auto e = ir::irreducible_edge(blocks, order, index)) {
            error = ir::unsupported(blocks[e->first].offset, "irreducible control flow");
            return false;
        }
        incoming.assign(blocks.size(), {});
        for (size_t bl = 0; bl < blocks.size(); ++bl) {
            ir::Successors s = blocks[bl].exit.successors();
            for (size_t k = 0; k < s.size(); ++k) incoming[s[k]].push_back({bl, k == 0});
            for (size_t i = 0; i < blocks[bl].phis.size(); ++i) phis[blocks[bl].phis[i].value] = {bl, i};
            for (size_t i = 0; i < blocks[bl].insts.size(); ++i)
                for (const auto& w : blocks[bl].insts[i].writes) defs[w.second] = {bl, i};
        }
        first.assign(blocks.size(), kFalse);
        when.assign(blocks.size(), kNoBool);
        wave_any.assign(blocks.size(), -1);
        left.assign(blocks.size(), kNoBool);
        if (live_quads)
            for (Value v : live_quad_sources(p)) quad_sources.insert(v);
        return true;
    }

    void reset() {
        b.clear();
        masks.clear();
        other.clear();
        seen.clear();
        scc_lane.clear();
        scc_quad.clear();
        quad_of.clear();
        scc_every.clear();
        std::fill(wave_any.begin(), wave_any.end(), int8_t(-1));
        joins.clear();
        phi_joins.clear();
        phi_join_ids.clear();
        std::fill(first.begin(), first.end(), kFalse);
        std::fill(when.begin(), when.end(), kNoBool);
        std::fill(left.begin(), left.end(), kNoBool);
        active.clear();
    }

    const Bool* find_mask(const Key& k) const {
        auto it = masks.find(k);
        if (it != masks.end()) return &it->second;
        auto jt = other.find(k);
        if (jt != other.end()) return &jt->second;
        return nullptr;
    }

    // The key of the mask `inst` reads (reads) or writes at `code`.
    Key key(const Inst& inst, bool reads, uint8_t code) const {
        auto value = [&](Reg r) { return reads ? inst.read(r) : inst.write(r); };
        Value lo = value(S(code));
        if (lo == kNone) return kNoKey;
        Value hi = lo;
        if (p.wave64) {
            hi = value(S(code + 1));
            if (hi == kNone) return kNoKey;
        }
        return {lo, hi};
    }

    size_t born(Value v) const {
        auto d = defs.find(v);
        if (d != defs.end()) return index[d->second.first];
        auto f = phis.find(v);
        if (f != phis.end()) return index[f->second.first];
        return 0;
    }

    Bool exec(const Inst& inst) {
        Key k = key(inst, true, kExec);
        return k != kNoKey ? mask(k).mask : kTrue;
    }

    // `c` narrowed by the branch at the end of `q` towards one successor.
    Bool edge(Bool c, size_t q, bool taken) {
        // a wide branch is the wave's decision: it says nothing about this lane's own bit
        if (wide.count(q)) return c;
        Bool w = when[q];
        if (w == kNoBool) return c;
        if (taken) return b.and_(c, w);
        Bool nw = b.not_(w);
        return b.and_(c, nw);
    }

    // Lane masks, branch conditions and forward-edge knowledge, block by
    // block in reverse postorder; returns EXEC at each instruction reading it.
    std::vector<std::vector<Bool>> masks_in_order() {
        auto input = [&](Reg reg) {
            for (const auto& i : p.inputs)
                if (i.first == reg) return i.second;
            return kNone;
        };
        Value lo = input(S(kExec));
        if (lo != kNone) {
            Value hi = lo;
            if (p.wave64) {
                Value h = input(S(kExec + 1));
                hi = h != kNone ? h : lo;
            }
            masks[{lo, hi}] = kTrue;
            active.insert(lo);
        }
        std::vector<std::vector<Bool>> execs(p.blocks.size());
        for (size_t bl = 0; bl < p.blocks.size(); ++bl) execs[bl].assign(p.blocks[bl].insts.size(), kNoBool);
        for (size_t n = 0; n < order.size(); ++n) {
            const size_t bl = order[n];
            Bool c = n == 0 ? kTrue : kFalse;
            for (size_t k = 0; k < incoming[bl].size(); ++k) {
                auto [q, taken] = incoming[bl][k];
                if (index[q] < n) {
                    Bool e = edge(first[q], q, taken);
                    c = b.or_(c, e);
                }
            }
            first[bl] = c;
            // EXEC joined at the block's entry holds the lanes that arrive.
            for (const auto& phi : p.blocks[bl].phis)
                if (phi.reg == S(kExec)) active.insert(phi.value);
            // EXEC where known in this block (read or written so far).
            Bool now = kNoBool;
            const auto& insts = p.blocks[bl].insts;
            for (size_t i = 0; i < insts.size(); ++i) {
                const Inst& inst = insts[i];
                if (inst.read(S(kExec)) != kNone) {
                    Bool e = exec(inst);
                    execs[bl][i] = e;
                    now = e;
                }
                step(inst, now);
                Key k = key(inst, false, kExec);
                if (k != kNoKey) {
                    const Bool* m = find_mask(k);
                    now = m ? *m : kNoBool;
                }
            }
            const ir::Exit& exit = p.blocks[bl].exit;
            if (exit.kind == ExitKind::Branch && !insts.empty()) {
                when[bl] = branch(insts.back());
                wave_any[bl] = wave_kind(insts.back());
            }
            // A branch a stripped form left out: the block only goes on.
            if (exit.kind == ExitKind::Jump && !insts.empty() && insts.back().name == "s_cbranch_execz")
                left[bl] = branch(insts.back());
        }
        return execs;
    }

    // Joins whose constant fails on some edge, and joins that need another
    // pass because a later edge turned out to derive from EXEC or VALU.
    void check_joins(const std::vector<Bool>& cond, std::vector<Value>& wrong, std::vector<Value>& new_derived) {
        std::unordered_set<Value> seen_derived;
        size_t j = 0, pj = 0;
        // Checking an argument can resolve another join; it is checked too.
        while (j < joins.size() || pj < phi_joins.size()) {
            while (j < joins.size()) {
                const size_t block = joins[j].block;
                const Value id = joins[j].id;
                const bool value = joins[j].value, was_derived = joins[j].derived;
                const std::vector<Key> args = joins[j].args;
                bool failed = false;
                for (size_t n = 0; n < args.size(); ++n) {
                    auto [q, taken] = incoming[block][n];
                    Bool e = edge(cond[q], q, taken);
                    Masked md = mask(args[n]);
                    Bool m = md.mask;
                    if (!was_derived && md.derived && !derived_phis.count(id) && seen_derived.insert(id).second)
                        new_derived.push_back(id);
                    if (!value) m = b.not_(m);
                    if (!failed && !b.implies(e, m)) {
                        wrong.push_back(id);
                        failed = true;
                    }
                }
                ++j;
            }
            while (pj < phi_joins.size()) {
                const Value id = phi_joins[pj].id;
                const bool was_derived = phi_joins[pj].derived;
                const std::vector<Key> args = phi_joins[pj].args;
                for (const Key& a : args) {
                    Masked md = mask(a);
                    if (!was_derived && md.derived && !derived_phis.count(id) && seen_derived.insert(id).second)
                        new_derived.push_back(id);
                }
                ++pj;
            }
        }
    }

    // The pair `k` is a copy of, where a console lane mask of 64 lanes was
    // copied one dword at a time (saved in lanes of a VGPR and read back, which
    // the program's form holds as moves).
    Key copied(const Key& k) const {
        if (!p.wave64) return kNoKey;
        const auto source = [&](Value v) {
            const auto d = defs.find(v);
            if (d == defs.end()) return kNone;
            const Inst& i = p.blocks[d->second.first].insts[d->second.second];
            if (i.name != "s_mov_b32" || i.reads.size() != 1 || !ir::is_s(i.reads[0].first)) return kNone;
            return i.reads[0].second;
        };
        const Value lo = source(k.first), hi = source(k.second);
        return lo == kNone || hi == kNone ? kNoKey : Key{lo, hi};
    }

    // The mask a value pair holds, and whether it derives from EXEC or a VALU
    // result.
    Masked mask(const Key& k) {
        {
            auto it = masks.find(k);
            if (it != masks.end()) return {true, it->second, true};
            auto jt = other.find(k);
            if (jt != other.end()) return {true, jt->second, false};
        }
        Masked r = join(k);
        if (!r.ok)
            if (const Key from = copied(k); from != kNoKey) r = mask(from);
        if (!r.ok) {
            auto lo_def = defs.find(k.first), hi_def = defs.find(k.second);
            const bool has_lo = lo_def != defs.end(), has_hi = hi_def != defs.end();
            Bool m = kNoBool;
            if (has_lo && has_hi && lo_def->second == hi_def->second) {
                const Inst& i = p.blocks[lo_def->second.first].insts[lo_def->second.second];
                SopMasks s;
                if (sop(i, s) && s.has_dst()) m = s.dst_mask;
            }
            // What an EXEC write the pass does not follow leaves there.
            auto exec_write = [&](bool has, const std::unordered_map<Value, Site>::iterator& d, Value v) {
                if (!has) return false;
                const Inst& i = p.blocks[d->second.first].insts[d->second.second];
                return i.write(S(kExec)) == v || i.write(S(kExec + 1)) == v;
            };
            bool derived = exec_write(has_lo, lo_def, k.first) || exec_write(has_hi, hi_def, k.second);
            // The atom holds both dwords as read here, so each lane tests its
            // own half however the two were written.
            if (m == kNoBool) {
                size_t bn = std::max(born(k.first), born(k.second));
                m = b.atom(atom_of(AtomKind::Opaque, k.first, k.second), bn);
            }
            r = {true, m, derived};
        }
        (r.derived ? masks : other)[k] = r.mask;
        return r;
    }

    // A mask joined by phis at a block entry, and whether a mask coming in on
    // a forward edge derives from EXEC or a VALU result.
    Masked join(const Key& k) {
        auto lo = phis.find(k.first), hi = phis.find(k.second);
        const bool has_lo = lo != phis.end(), has_hi = hi != phis.end();
        size_t block;
        if (has_lo && has_hi && lo->second.first != hi->second.first) return {};
        if (has_lo)
            block = lo->second.first;
        else if (has_hi)
            block = hi->second.first;
        else
            return {};
        const Block& target = p.blocks[block];
        const size_t lo_i = has_lo ? lo->second.second : 0, hi_i = has_hi ? hi->second.second : 0;
        std::vector<Key> args;
        args.reserve(target.preds.size());
        for (size_t n = 0; n < target.preds.size(); ++n)
            args.push_back({has_lo ? target.phis[lo_i].args[n] : k.first, has_hi ? target.phis[hi_i].args[n] : k.second});
        const Value id = has_lo ? k.first : k.second;
        bool derived = derived_phis.count(id) != 0;
        // (edge condition, mask) per forward edge; back edges come later.
        std::vector<std::pair<Bool, Bool>> forward;
        for (size_t n = 0; n < args.size(); ++n) {
            auto [q, taken] = incoming[block][n];
            if (index[q] < index[block]) {
                Masked md = mask(args[n]);
                derived |= md.derived;
                Bool e = edge(first[q], q, taken);
                forward.push_back({e, md.mask});
            } else {
                seen.push_back(args[n]);
            }
        }
        if (forward.size() == args.size() && !forward.empty()) {
            Bool m = forward[0].second;
            bool all = true;
            for (const auto& f : forward) all &= f.second == m;
            if (all) return {true, m, derived};
        }
        if (!unresolved.count(id)) {
            for (bool value : {true, false}) {
                bool holds = true;
                for (const auto& [e, m0] : forward) {
                    Bool m = value ? m0 : b.not_(m0);
                    if (!b.implies(e, m)) {
                        holds = false;
                        break;
                    }
                }
                if (holds) {
                    joins.push_back(Join{block, id, value, derived, args});
                    return {true, value ? kTrue : kFalse, derived};
                }
            }
        }
        if (phi_join_ids.insert(id).second) phi_joins.push_back(PhiJoin{block, id, derived, args});
        size_t bn = index[block];
        return {true, b.atom(atom_of(AtomKind::Phi, id), bn), derived};
    }

    Masked operand(const Inst& inst, const Operand& op) {
        const bool wave64 = p.wave64;
        auto constant = [&](uint64_t v) {
            if (!wave64) v &= 0xFFFFFFFFull;
            if (v == 0) return kFalse;
            if (v == (~uint64_t(0) >> (wave64 ? 0 : 32))) return kTrue;
            return b.atom(atom_of(AtomKind::Constant, 0, 0, v), 0);
        };
        if (op.kind == VICIOUS_GFX10_OP_SCALAR && op.a != gfx10::kNull) {
            Key k = key(inst, true, op.a);
            if (k == kNoKey) return {};
            return mask(k);
        }
        if (op.kind == VICIOUS_GFX10_OP_CONST && op.a >= 128 && op.a <= 208) {
            int64_t v = op.a <= 192 ? int64_t(op.a) - 128 : 192 - int64_t(op.a);
            return {true, constant(uint64_t(v)), false};
        }
        if (op.kind == VICIOUS_GFX10_OP_LITERAL) return {true, constant(uint64_t(op.value)), false};
        return {};
    }

    // Lane-mask meaning of a lane-width scalar operation. False: none.
    bool sop(const Inst& inst, SopMasks& out) {
        if (inst.fields.form != VICIOUS_GFX10_F_SOP) return false;
        std::string_view width = p.wave64 ? "_b64" : "_b32";
        std::string_view name = inst.name;
        if (!ir::starts(name, "s_") || !ir::ends(name.substr(2), width)) return false;
        std::string_view op = name.substr(2, name.size() - 2 - width.size());
        const std::vector<Operand> src = ir::ops(inst.fields);
        Key dst = kNoKey;
        if (inst.fields.dst.kind == VICIOUS_GFX10_OP_SCALAR && inst.fields.dst.a != gfx10::kNull)
            dst = key(inst, false, inst.fields.dst.a);
        const Key exec_out = key(inst, false, kExec);
        int save = -1;  // 1 saveexec, 0 wrexec
        std::string_view f = op;
        if (ir::ends(op, "_saveexec")) {
            save = 1;
            f = op.substr(0, op.size() - 9);
        } else if (ir::ends(op, "_wrexec")) {
            save = 0;
            f = op.substr(0, op.size() - 7);
        }
        bool derived = exec_out != kNoKey || save >= 0;
        auto arg = [&](size_t n, Bool& m) {
            if (n >= src.size()) return false;
            Masked md = operand(inst, src[n]);
            if (!md.ok) return false;
            derived |= md.derived;
            m = md.mask;
            return true;
        };
        auto finish = [&](Bool dst_mask, Bool exec_mask, Bool scc) {
            out = SopMasks{};
            if (dst != kNoKey) {
                out.dst = dst;
                out.dst_mask = dst_mask;
            }
            if (exec_out != kNoKey) {
                out.exec = exec_out;
                out.exec_mask = exec_mask;
            }
            out.derived = derived;
            out.scc = scc;
            return true;
        };
        if (save >= 0) {
            Bool s;
            if (!arg(0, s)) return false;
            Bool e = exec(inst);
            Bool nw;
            if (!combine(f, s, e, nw)) return false;
            Bool saved = save == 1 ? e : nw;
            return finish(saved, nw, nw);
        }
        Bool result, scc = kNoBool;
        if (op == "mov") {
            if (!arg(0, result)) return false;
        } else if (op == "not") {
            Bool a;
            if (!arg(0, a)) return false;
            result = scc = b.not_(a);
        } else if (op == "wqm") {
            Bool a;
            if (!arg(0, a)) return false;
            Key k = dst != kNoKey ? dst : exec_out;
            if (k == kNoKey) return false;
            // The quads of a mask a kill left are those that did not leave there.
            const auto live = quad_of.find(src[0].kind == VICIOUS_GFX10_OP_SCALAR ? inst.read(S(src[0].a)) : kNone);
            const Bool q = live != quad_of.end() ? live->second : b.atom(atom_of(AtomKind::Quad, k.first), born(k.first));
            result = scc = b.or_(a, q);
        } else if (op == "cselect") {
            Bool a, c;
            if (!arg(0, a) || !arg(1, c)) return false;
            Value s = inst.read(kScc);
            if (s == kNone) return false;
            if (clear_after_loop(s)) {
                result = c;
            } else {
                size_t bn = born(s);
                Bool u = b.atom(atom_of(AtomKind::Uniform, s), bn);
                result = b.ite(u, a, c);
            }
        } else {
            Bool a, c;
            if (!arg(0, a) || !arg(1, c)) return false;
            if (!combine(op, a, c, result)) return false;
            scc = result;
        }
        return finish(result, result, scc);
    }

    // Whether SCC value `scc` is clear wherever it is read: written before an
    // s_cbranch_execnz that closes a loop as "the EXEC it leaves is not empty".
    bool clear_after_loop(Value scc) const {
        auto d = defs.find(scc);
        if (d == defs.end()) return false;
        const auto [bl, i] = d->second;
        const Block& block = p.blocks[bl];
        if (i >= block.insts.size() || block.insts.empty()) return false;
        const Inst& writer = block.insts[i];
        const Inst& last = block.insts.back();
        const Value e = writer.write(S(kExec));
        const bool back = block.exit.kind == ExitKind::Branch && index[block.exit.a] <= index[bl];
        return back && i + 2 == block.insts.size() && e != kNone && last.name == "s_cbranch_execnz" &&
               last.read(S(kExec)) == e && (!p.wave64 || last.read(S(kExec + 1)) == writer.write(S(kExec + 1)));
    }

    bool combine(std::string_view f, Bool a, Bool c, Bool& r) {
        if (f == "and")
            r = b.and_(a, c);
        else if (f == "or")
            r = b.or_(a, c);
        else if (f == "xor")
            r = b.xor_(a, c);
        else if (f == "andn2") {
            Bool nc = b.not_(c);
            r = b.and_(a, nc);
        } else if (f == "orn2") {
            Bool nc = b.not_(c);
            r = b.or_(a, nc);
        } else if (f == "andn1") {
            Bool na = b.not_(a);
            r = b.and_(na, c);
        } else if (f == "orn1") {
            Bool na = b.not_(a);
            r = b.or_(na, c);
        } else if (f == "nand") {
            Bool x = b.and_(a, c);
            r = b.not_(x);
        } else if (f == "nor") {
            Bool x = b.or_(a, c);
            r = b.not_(x);
        } else if (f == "xnor") {
            Bool x = b.xor_(a, c);
            r = b.not_(x);
        } else
            return false;
        return true;
    }

    // Records the masks `inst` defines; `now` is EXEC there, if known.
    void step(const Inst& inst, Bool now) {
        std::string_view name = inst.name;
        if (inst.fields.form == VICIOUS_GFX10_F_SOP) {
            const std::vector<Operand> src = ir::ops(inst.fields);
            bool takes_mask = false;
            for (const Operand& s : src) {
                if (s.kind != VICIOUS_GFX10_OP_SCALAR || s.a == gfx10::kNull) continue;
                Key k = key(inst, true, s.a);
                if (k == kNoKey) continue;
                bool phi = phis.count(k.first) || phis.count(k.second) || copied(k) != kNoKey;
                bool t = masks.count(k) != 0;
                if (!t && phi) t = mask(k).derived;
                takes_mask |= t;
            }
            bool touches_exec = inst.write(S(kExec)) != kNone || inst.read(S(kExec)) != kNone;
            SopMasks r;
            if ((takes_mask || touches_exec) && sop(inst, r) && r.derived) {
                auto record = [&](const Key& k, Bool m) {
                    masks[k] = m;
                    // EXEC itself holds the lanes that run here.
                    if ((r.has_exec() && r.exec == k) || (now != kNoBool && b.implies(m, now))) active.insert(k.first);
                };
                if (r.has_dst()) record(r.dst, r.dst_mask);
                if (r.has_exec()) record(r.exec, r.exec_mask);
                Value scc = inst.write(kScc);
                if (scc != kNone && r.scc != kNoBool) {
                    scc_lane[scc] = r.scc;
                    // A kill: SCC is "the result is not zero", and s_wqm widens the
                    // result into EXEC past the branch on it.
                    if (r.has_dst() && !r.has_exec() && r.dst_mask == r.scc && quad_sources.count(r.dst.first)) {
                        size_t bn = born(r.dst.first);
                        Bool q = b.atom(atom_of(AtomKind::QuadLive, r.dst.first), bn);
                        scc_quad[scc] = q;
                        quad_of[r.dst.first] = q;
                    }
                }
            }
            // s_cmp_eq/lg of a mask: "no lane differs" per lane.
            std::string_view width = p.wave64 ? "64" : "32";
            if (takes_mask && ir::starts(name, "s_cmp_")) {
                std::string_view rest = name.substr(6);
                Value scc = inst.write(kScc);
                if (scc != kNone && ir::ends(rest, width)) {
                    std::string_view stem = rest.substr(0, rest.size() - width.size());
                    if ((stem == "eq_u" || stem == "lg_u") && src.size() == 2) {
                        Masked a = operand(inst, src[0]);
                        Masked c = operand(inst, src[1]);
                        if (a.ok && c.ok) {
                            Bool ne = b.xor_(a.mask, c.mask);
                            Bool m = ir::starts(rest, "eq") ? b.not_(ne) : ne;
                            scc_lane[scc] = m;
                            if (ir::starts(rest, "eq")) scc_every.insert(scc);
                        }
                    }
                }
            }
            // s_bcnt1 of a mask every running lane sees alike: its SCC, "some
            // lane is set", is each lane's own bit.
            if (takes_mask && ir::starts(name, "s_bcnt1_i32_b")) {
                Value scc = inst.write(kScc);
                if (scc != kNone && src.size() == 1) {
                    Masked a = operand(inst, src[0]);
                    if (a.ok && a.derived) {
                        Bool e = now != kNoBool ? now : kTrue;
                        Bool own = b.given(a.mask, e);
                        if (b.implies(a.mask, e)) {
                            bool uniform = true;
                            for (const Atom& x : b.support(own)) uniform &= x.kind == AtomKind::Uniform;
                            if (uniform) scc_lane[scc] = own;
                        }
                    }
                }
            }
        } else if (inst.fields.form == VICIOUS_GFX10_F_VALU) {
            const Bool e = exec(inst);
            const std::vector<Operand> src = ir::ops(inst.fields);
            auto lane = [&](const Key& k) {
                size_t bn = born(k.first);
                Bool a = b.atom(atom_of(AtomKind::Lane, k.first), bn);
                Bool m = b.and_(e, a);
                masks[k] = m;
                active.insert(k.first);
            };
            // A select reads a mask nothing else may: a join of compare results
            // is resolved here, as for EXEC. A carry-in is only recorded.
            if ((name == "v_cndmask_b32" || ir::has(name, "_co_ci_")) && src.size() > 2 &&
                src[2].kind == VICIOUS_GFX10_OP_SCALAR && src[2].a != gfx10::kNull) {
                Key k = key(inst, true, src[2].a);
                if (k != kNoKey) {
                    if (name == "v_cndmask_b32")
                        mask(k);
                    else
                        seen.push_back(k);
                }
            }
            if (name == "v_div_fmas_f32" || name == "v_div_fmas_f64") {
                Key k = key(inst, true, kVcc);
                if (k != kNoKey) mask(k);
            }
            if (ir::starts(name, "v_cmpx")) {
                Key k = key(inst, false, kExec);
                if (k != kNoKey) lane(k);
            } else {
                std::vector<Operand> outs;
                if (ir::present(inst.fields.dst) && ir::starts(name, "v_cmp")) outs.push_back(inst.fields.dst);
                if (ir::present(inst.fields.carry)) outs.push_back(inst.fields.carry);
                for (const Operand& o : outs) {
                    if (o.kind != VICIOUS_GFX10_OP_SCALAR) continue;
                    Key k = key(inst, false, o.a);
                    if (k != kNoKey) lane(k);
                }
            }
        }
    }

    // How the console decides the branch `inst` on a lane mask: taken when
    // some lane's `when` holds (1) or every lane's does (0); -1 for a branch on
    // a scalar condition.
    int8_t wave_kind(const Inst& inst) const {
        std::string_view n = inst.name;
        if (n == "s_cbranch_execnz" || n == "s_cbranch_vccnz") return 1;
        if (n == "s_cbranch_execz" || n == "s_cbranch_vccz") return 0;
        if (n == "s_cbranch_scc0" || n == "s_cbranch_scc1") {
            Value scc = inst.read(kScc);
            if (scc == kNone || !scc_lane.count(scc)) return -1;
            bool every = scc_every.count(scc) != 0;
            return int8_t((n == "s_cbranch_scc1") != every);
        }
        return -1;
    }

    // The per-lane condition under which a block's closing branch is taken.
    Bool branch(const Inst& inst) {
        Bool e = exec(inst);
        std::string_view n = inst.name;
        if (n == "s_cbranch_execz") return b.not_(e);
        if (n == "s_cbranch_execnz") return e;
        if (n == "s_cbranch_vccz" || n == "s_cbranch_vccnz") {
            Key k = key(inst, true, kVcc);
            Bool vcc = k != kNoKey ? mask(k).mask : kFalse;
            Bool any = b.and_(vcc, e);
            return ir::ends(n, "nz") ? any : b.not_(any);
        }
        Value scc = inst.read(kScc);
        if (scc == kNone) return kFalse;
        Bool set;
        auto q = scc_quad.find(scc);
        auto l = scc_lane.find(scc);
        if (q != scc_quad.end())
            set = q->second;
        else if (l != scc_lane.end())
            set = l->second;
        else {
            size_t bn = born(scc);
            set = b.atom(atom_of(AtomKind::Uniform, scc), bn);
        }
        return n == "s_cbranch_scc1" ? set : b.not_(set);
    }

    // What a lane knows on entering each block, to a fixpoint.
    bool paths(std::vector<Bool>& cond, ir::Error& error) {
        const size_t n = p.blocks.size();
        cond.assign(n, kFalse);
        if (!order.empty()) cond[order[0]] = kTrue;
        // A block is worked out again only once one before it has changed.
        size_t step = 1;
        std::vector<size_t> changed_at(n, 1), made_at(n, 0);
        for (size_t round = 0; round < kMaxRounds; ++round) {
            bool changed = false;
            for (size_t i = 1; i < order.size(); ++i) {
                const size_t s = order[i];
                bool due = made_at[s] == 0;
                for (const auto& in : incoming[s]) due |= changed_at[in.first] > made_at[s];
                if (!due) continue;
                made_at[s] = step;
                Bool c = kFalse;
                for (size_t k = 0; k < incoming[s].size(); ++k) {
                    auto [q, taken] = incoming[s][k];
                    Bool e = edge(cond[q], q, taken);
                    if (i <= index[q]) e = b.forget(e, i);
                    c = b.or_(c, e);
                }
                if (c != cond[s]) {
                    cond[s] = c;
                    changed_at[s] = ++step;
                    changed = true;
                }
            }
            if (b.overflowed()) {
                error = kTooLarge;
                return false;
            }
            if (!changed) return true;
        }
        error = ir::isa(0, "lane conditions do not settle");
        return false;
    }

    bool finish(const std::vector<std::vector<Bool>>& execs, const std::vector<Bool>& cond, Structured& out,
                ir::Error& error) {
        std::vector<PhiJoin> pjs = std::move(phi_joins);
        phi_joins.clear();
        std::vector<std::pair<Value, std::vector<Bool>>> phi_masks;
        phi_masks.reserve(pjs.size());
        // (per joined mask: its block, and what each edge brings where the edge
        // is taken; only where a stripped form left a branch out)
        const std::vector<ir::Left> sites = ir::left(p);
        struct Joined {
            Value id;
            size_t block;
            std::vector<Bool> brought;
        };
        std::vector<Joined> joined;
        for (const PhiJoin& pj : pjs) {
            std::vector<Bool> brought, inc;
            for (size_t n = 0; n < pj.args.size(); ++n) {
                auto [q, taken] = incoming[pj.block][n];
                Bool e = edge(cond[q], q, taken);
                Bool m = mask(pj.args[n]).mask;
                if (!sites.empty()) brought.push_back(b.and_(m, e));
                inc.push_back(b.given(m, e));
            }
            if (!sites.empty()) joined.push_back({pj.id, pj.block, std::move(brought)});
            phi_masks.push_back({pj.id, std::move(inc)});
        }
        const auto& blocks = p.blocks;
        std::vector<std::vector<Bool>> guards(blocks.size());
        for (size_t n = 0; n < blocks.size(); ++n) {
            guards[n].reserve(blocks[n].insts.size());
            // (one EXEC stands over many instructions in a row)
            Bool last = kNoBool, last_guard = kNoBool;
            for (size_t i = 0; i < blocks[n].insts.size(); ++i) {
                const Bool e = execs[n][i];
                if (e == kNoBool || ir::is_scalar_form(blocks[n].insts[i].fields))
                    guards[n].push_back(kNoBool);
                else {
                    if (e != last) {
                        last = e;
                        last_guard = b.implies(cond[n], e) ? kNoBool : b.given(e, cond[n]);
                    }
                    guards[n].push_back(last_guard);
                }
            }
        }
        std::vector<LaneExit> exits(blocks.size());
        for (size_t n = 0; n < blocks.size(); ++n) {
            const ir::Exit& x = blocks[n].exit;
            exits[n].kind = x.kind;
            if (x.kind == ExitKind::Jump) {
                exits[n].taken = x.a;
            } else if (x.kind == ExitKind::Branch) {
                exits[n].when = b.given(when[n] != kNoBool ? when[n] : kFalse, cond[n]);
                exits[n].taken = x.a;
                exits[n].not_taken = x.b;
            }
        }
        if (b.overflowed()) {
            error = kTooLarge;
            return false;
        }
        // Exports go by low dword. A low dword read with two high dwords names
        // no one mask: it is left out.
        std::unordered_map<Value, Value> high;
        std::unordered_set<Value> split;
        auto note = [&](const Key& k) {
            auto [it, fresh] = high.emplace(k.first, k.second);
            if (!fresh && it->second != k.second) split.insert(k.first);
        };
        for (const auto& [k, m] : masks) note(k);
        for (const auto& [k, m] : other) note(k);
        for (const Key& k : seen) note(k);
        for (auto it = masks.begin(); it != masks.end();)
            it = split.count(it->first.first) ? masks.erase(it) : std::next(it);
        for (auto it = active.begin(); it != active.end();) it = split.count(*it) ? active.erase(it) : std::next(it);
        std::vector<std::pair<size_t, Bool>> lefts;
        std::unordered_set<uint64_t> revived_set;
        std::vector<std::pair<size_t, size_t>> revived;
        std::vector<size_t> leaks;
        for (const ir::Left& site : sites) {
            const Bool gone = left[site.block];
            if (gone == kNoBool) continue;
            const Bool stayed = b.not_(gone);
            // Masks joined inside the region hold only lanes that stayed if every
            // edge brings only such lanes, taking the same of the other joins:
            // the largest set of joins for which that holds.
            std::vector<size_t> tame;
            for (size_t j = 0; j < joined.size(); ++j)
                if (site.region[joined[j].block]) tame.push_back(j);
            Bool known;
            for (;;) {
                known = kTrue;
                for (size_t j : tame) {
                    size_t bn = index[joined[j].block];
                    Bool phi = b.atom(atom_of(AtomKind::Phi, joined[j].id), bn);
                    Bool nphi = b.not_(phi);
                    Bool within = b.or_(nphi, stayed);
                    known = b.and_(known, within);
                }
                const size_t before = tame.size();
                std::vector<size_t> kept;
                for (size_t j : tame) {
                    bool all = true;
                    for (Bool m : joined[j].brought) {
                        Bool x = b.and_(m, known);
                        if (!b.implies(x, stayed)) {
                            all = false;
                            break;
                        }
                    }
                    if (all) kept.push_back(j);
                }
                tame = std::move(kept);
                if (tame.size() == before) break;
            }
            for (size_t x = 0; x < blocks.size(); ++x) {
                if (!site.region[x]) continue;
                for (size_t i = 0; i < execs[x].size(); ++i) {
                    Bool e = execs[x][i];
                    if (e == kNoBool) continue;
                    e = b.and_(e, cond[x]);
                    e = b.and_(e, known);
                    if (!b.implies(e, stayed) && revived_set.insert(uint64_t(x) << 32 | i).second)
                        revived.push_back({x, i});
                }
            }
            // EXEC as the region leaves it.
            std::vector<std::pair<Key, Bool>> handed;
            for (size_t t = 0; t < blocks.size(); ++t) {
                if (site.region[t]) continue;
                const Block& block = blocks[t];
                auto arg = [&](Reg reg, size_t n) {
                    for (const auto& f : block.phis)
                        if (f.reg == reg) return f.args[n];
                    return kNone;
                };
                for (size_t n = 0; n < incoming[t].size(); ++n) {
                    auto [q, taken] = incoming[t][n];
                    if (!site.region[q]) continue;
                    Value lo = arg(S(kExec), n);
                    if (lo == kNone) continue;
                    Value hi = lo;
                    if (p.wave64) {
                        Value h = arg(S(kExec + 1), n);
                        hi = h != kNone ? h : lo;
                    }
                    Bool e = edge(cond[q], q, taken);
                    handed.push_back({{lo, hi}, e});
                }
                for (const Inst& inst : block.insts) {
                    Key k = key(inst, true, kExec);
                    if (k == kNoKey) continue;
                    size_t made = kMax;
                    auto d = defs.find(k.first);
                    if (d != defs.end())
                        made = d->second.first;
                    else {
                        auto f = phis.find(k.first);
                        if (f != phis.end()) made = f->second.first;
                    }
                    if (made != kMax && site.region[made]) handed.push_back({k, kTrue});
                }
            }
            for (const auto& [k, e] : handed) {
                const Bool* mp = find_mask(k);
                if (!mp) continue;
                Bool m = b.and_(*mp, e);
                m = b.and_(m, known);
                if (!b.implies(m, stayed) && std::find(leaks.begin(), leaks.end(), site.block) == leaks.end())
                    leaks.push_back(site.block);
            }
            Bool g = b.given(gone, cond[site.block]);
            bool replaced = false;
            for (auto& l : lefts)
                if (l.first == site.block) {
                    l.second = g;
                    replaced = true;
                }
            if (!replaced) lefts.push_back({site.block, g});
        }
        if (!sites.empty() && b.overflowed()) {
            error = kTooLarge;
            return false;
        }
        out.masks.clear();
        out.highs.clear();
        out.paired_masks.clear();
        for (const auto& [k, m] : masks) {
            out.masks.push_back({k.first, m});
            if (k.first != k.second) out.highs.push_back({k.second, k.first});
            if (p.wave64) out.paired_masks.push_back({k, m});
        }
        out.active.assign(active.begin(), active.end());
        out.wide.assign(wide.begin(), wide.end());
        out.wave_any = wave_any;
        out.scc_some.clear();
        for (const auto& [scc, m] : scc_lane)
            if (!scc_every.count(scc)) out.scc_some.push_back({scc, m});
        out.phi_masks = std::move(phi_masks);
        out.left = std::move(lefts);
        out.revived = std::move(revived);
        out.leaks = std::move(leaks);
        out.bools = std::move(b);
        out.exits = std::move(exits);
        out.guards = std::move(guards);
        out.reach = cond;
        return true;
    }
};

}  // namespace

std::vector<Value> live_quad_sources(const Program& p) {
    std::vector<Value> out;
    for (const auto& block : p.blocks)
        for (const auto& inst : block.insts)
            if (ir::starts(inst.name, "s_wqm_b"))
                for (const auto& r : inst.reads)
                    if (ir::is_s(r.first)) out.push_back(r.second);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool structure_wide(const Program& p, const std::vector<size_t>& wide, bool live_quads, Structured& out,
                    ir::Error& error) {
    Lanes l(p);
    if (!l.init(live_quads, error)) return false;
    l.wide.insert(wide.begin(), wide.end());
    for (;;) {
        std::vector<std::vector<Bool>> execs = l.masks_in_order();
        std::vector<Bool> cond;
        if (!l.paths(cond, error)) return false;
        std::vector<Value> wrong, new_derived;
        l.check_joins(cond, wrong, new_derived);
        if (l.b.overflowed()) {
            error = kTooLarge;
            return false;
        }
        if (wrong.empty() && new_derived.empty()) return l.finish(execs, cond, out, error);
        l.unresolved.insert(wrong.begin(), wrong.end());
        l.derived_phis.insert(new_derived.begin(), new_derived.end());
        l.reset();
    }
}

}  // namespace vicious::shader::structure
