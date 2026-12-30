// What every lane of a console wave holds alike (alike.h).
#include "shader/emit/alike.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <string_view>

#include "shader/emit/lower.h"
#include "shader/emit/wave.h"
#include "shader/gfx10/isa.h"

namespace vicious::shader::emit::alike {
namespace {

using ir::Reg;
using ir::Value;
using structure::Atom;
using structure::AtomKind;
using structure::Bool;

constexpr uint8_t EXEC = gfx10::kExec;

bool exec_reg(Reg r) { return ir::is_s(r) && (ir::number(r) == EXEC || ir::number(r) == EXEC + 1); }

using BoolAlike = std::function<bool(const Alike&, Bool, size_t)>;

// A sample or gather whose level comes from the lanes around it (no _l,
// _lz, _d or _cd in its name).
bool implicit_level(std::string_view name) {
    if (!name.starts_with("image_sample") && !name.starts_with("image_gather4")) return false;
    size_t at = name.find('_');
    at = at == std::string_view::npos ? at : name.find('_', at + 1);
    while (at != std::string_view::npos) {
        const size_t end = name.find('_', at + 1);
        const std::string_view part = name.substr(at + 1, end == std::string_view::npos ? end : end - at - 1);
        if (part == "l" || part == "lz" || part == "d" || part == "cd") return false;
        at = end;
    }
    return true;
}

// What else keeps a vector operation's result from
// being alike in every lane, past its operands.
template <class MaskAlike>
bool valu_strict(const ir::Inst& inst, std::string_view name, const Alike& a, size_t b, const MaskAlike& mask_alike) {
    const auto& f = inst.fields;
    // An attribute's value differs by the lane's primitive; a register
    // index may differ by lane.
    if (name.starts_with("v_interp") || name.starts_with("v_movrel") || name == "v_swaprel_b32") return false;
    // VCCZ, EXECZ and the LDS direct value as sources.
    for (uint32_t s = 0; s < f.list_len; ++s)
        if (f.list[s].kind == VICIOUS_GFX10_OP_CONST && (f.list[s].a == 251 || f.list[s].a == 252 || f.list[s].a == 254))
            return false;
    // An accumulating operation also reads the register it writes.
    const bool accumulates = name.starts_with("v_mac_") || name.starts_with("v_fmac_") ||
                             name.starts_with("v_pk_fmac_") || name.starts_with("v_dot2c_") ||
                             name.starts_with("v_dot4c_");
    if (accumulates && f.dst.kind == VICIOUS_GFX10_OP_VECTOR) {
        for (unsigned r = f.dst.a; r < unsigned(f.dst.a) + std::max<unsigned>(f.dst.b, 1u) && r < 256; ++r) {
            const Value old = inst.read(ir::V(r));
            if (old == ir::kNone || !a.holds(old, b)) return false;
        }
    }
    // A select or a carry in: each lane takes its bit of the mask.
    std::optional<ir::Operand> selector;
    if (name == "v_cndmask_b32" || name.ends_with("_co_ci_u32")) {
        selector = f.list_len > 2 ? f.list[2] : ir::Operand{VICIOUS_GFX10_OP_SCALAR, ir::kVcc, 2, 0, 0};
    } else if (name.starts_with("v_div_fmas")) {
        selector = ir::Operand{VICIOUS_GFX10_OP_SCALAR, ir::kVcc, 2, 0, 0};
    }
    if (selector) {
        if (selector->kind == VICIOUS_GFX10_OP_CONST && (selector->a == 128 || selector->a == 193)) return true;
        if (selector->kind != VICIOUS_GFX10_OP_SCALAR) return false;
        const Value m = inst.read(ir::S(selector->a));
        if (m == ir::kNone || !mask_alike(m)) return false;
    }
    return true;
}

// Whether an instruction writes 16 bits of its register and leaves the others:
// the 16-bit operations but the packed ones, and the loads of one half.
bool keeps_half(const ir::Inst& inst) {
    const std::string_view name = inst.name;
    if (name.starts_with("v_pk_") || name.starts_with("v_cmp")) return false;
    if (name.find("_d16") != std::string_view::npos || name.starts_with("v_mad_mixlo") || name.starts_with("v_mad_mixhi") ||
        name.starts_with("v_fma_mixlo") || name.starts_with("v_fma_mixhi"))
        return true;
    if (inst.fields.form != VICIOUS_GFX10_F_VALU || !name.starts_with("v_")) return false;
    // (what a conversion makes is the first type of its name)
    if (name.starts_with("v_cvt_")) return name.starts_with("v_cvt_f16_") || name.starts_with("v_cvt_u16_") || name.starts_with("v_cvt_i16_");
    return name.ends_with("_f16") || name.ends_with("_i16") || name.ends_with("_u16") || name.ends_with("_b16");
}

// Whether instruction `i` of block `b` writes numbers alike in every lane of
// the console wave, and (a compare, a carry) lane bits alike in every lane,
// given what is alike so far.
std::pair<bool, bool> rule(const ir::Program& p, const structure::Structured& st, const StIndex& ix, const Alike& a,
                           size_t b, size_t i, const ir::Inst& inst, const std::vector<Value>& own_reads,
                           const BoolAlike& bool_alike) {
    const std::string_view name = inst.name;
    const auto low_of = [&](Value v) {
        const auto it = ix.highs.find(v);
        return it == ix.highs.end() ? v : it->second;
    };
    // a lane mask as an operand: every lane's bit of it alike
    const auto mask_alike = [&](Value v) {
        const auto it = ix.masks.find(low_of(v));
        return it != ix.masks.end() && bool_alike(a, it->second, b);
    };
    // every register the instruction reads as an operand (not EXEC, which
    // masks it, nor the old value of a VGPR it writes, which only lanes
    // outside EXEC keep)
    const auto operands = [&] {
        const std::vector<Reg> regs = ir::operand_reads(inst, p.wave64, p.vgprs);
        for (const auto& [reg, x] : inst.reads) {
            if (std::find(regs.begin(), regs.end(), reg) == regs.end() || exec_reg(reg)) continue;
            const bool ok = ir::is_s(reg) && ix.is_mask(x) ? mask_alike(x) : a.holds(x, b);
            if (!ok) return false;
        }
        return true;
    };
    // lanes outside EXEC keep the old value: alike only if every lane is
    // outside or none is, and the old value is alike too; so is the half of
    // its register a 16-bit write leaves
    const auto guard = [&] {
        const Bool g = st.guards[b][i];
        if (g == structure::kNoBool && !keeps_half(inst)) return true;
        if (g != structure::kNoBool && !bool_alike(a, g, b)) return false;
        for (const auto& w : inst.writes) {
            if (!ir::is_v(w.first)) continue;
            const Value old = inst.read(w.first);
            if (old != ir::kNone && !a.holds(old, b)) return false;
        }
        return true;
    };
    const auto reads_alike = [&] {
        for (const auto& r : inst.reads)
            if (!a.holds(r.second, b)) return false;
        return true;
    };
    const auto& f = inst.fields;
    switch (f.form) {
        case VICIOUS_GFX10_F_SOP: {
            bool masky = false;
            for (const auto& [r, w] : inst.writes) masky = masky || (ir::is_s(r) && (ix.is_mask(w) || exec_reg(r)));
            if (masky) {
                // SCC of a mask operation as data is "some lane of the wave has
                // it": the halves exchange it where both stand
                return {a.all[b], false};
            }
            if (reads_mask_as_data(ix, inst)) {
                // a ballot: the halves exchange it where the mask is written, if
                // both stand there
                for (const auto& [reg, x] : inst.reads) {
                    bool ok;
                    if (exec_reg(reg) || ix.is_mask(x)) {
                        const auto d = a.def.find(low_of(x));
                        ok = d == a.def.end() || a.all[d->second];
                    } else {
                        ok = a.holds(x, b);
                    }
                    if (!ok) return {false, false};
                }
                return {true, false};
            }
            return {reads_alike(), false};
        }
        case VICIOUS_GFX10_F_SMEM:
            return {reads_alike(), false};
        case VICIOUS_GFX10_F_VALU: {
            if (name == "v_readfirstlane_b32") {
                for (const auto& w : inst.writes)
                    if (std::find(own_reads.begin(), own_reads.end(), w.second) != own_reads.end()) return {false, false};
                // of a value alike in every lane, the lane's own; else the
                // halves exchange the first lane's where both stand
                Value src = ir::kNone;
                if (f.list_len > 0 && f.list[0].kind == VICIOUS_GFX10_OP_VECTOR) src = inst.read(ir::V(f.list[0].a));
                return {(src != ir::kNone && a.holds(src, b)) || a.all[b], false};
            }
            // the lane that holds it gives it to both halves where both stand
            if (name == "v_readlane_b32") return {a.all[b], false};
            if (f.dpp != VICIOUS_GFX10_DPP_NONE || f.has_sdwa || name.starts_with("v_mbcnt") ||
                name.starts_with("v_cmpx") || name.find("lane") != std::string_view::npos)
                return {false, false};
            // (EXEC named as a source is a lane mask read lane by lane)
            for (uint32_t s = 0; s < f.list_len; ++s)
                if (f.list[s].kind == VICIOUS_GFX10_OP_SCALAR && (f.list[s].a == EXEC || f.list[s].a == EXEC + 1))
                    return {false, false};
            if (!valu_strict(inst, name, a, b, mask_alike)) return {false, false};
            const bool ops = operands();
            return {ops && guard(), ops};
        }
        // a load at an address alike in every lane reads one value
        case VICIOUS_GFX10_F_BUFFER:
            if (name.starts_with("buffer_load_")) return {operands() && guard(), false};
            return {false, false};
        case VICIOUS_GFX10_F_IMAGE:
            if (name.starts_with("image_load") || name.starts_with("image_sample") || name.starts_with("image_gather")) {
                if (implicit_level(name)) return {false, false};
                return {operands() && guard(), false};
            }
            return {false, false};
        default:
            return {false, false};
    }
}

}  // namespace

bool Alike::holds(Value v, size_t at) const { return same.contains(v) && one_round(v, at); }

// Whether the lanes in block `at` all hold `v` from the same round of every
// loop around its writer: `at` is in the loop, or the wave leaves the loop
// together.
bool Alike::one_round(Value v, size_t at) const {
    const auto it = def.find(v);
    if (it == def.end()) return true;
    for (const size_t l : inside[it->second])
        if (!loops[l].blocks[at] && !left_together[l]) return false;
    return true;
}

std::optional<std::vector<size_t>> Alike::branches_around(const structure::Structured& st,
                                                          const std::vector<size_t>& needs) const {
    std::vector<size_t> out;
    for (const auto& [d, region] : regions) {
        if (together[d]) continue;
        bool needed = false;
        for (const size_t b : needs) needed = needed || (b < region.size() && region[b]);
        // A branch on a scalar the lanes do not hold alike is not one the
        // halves can vote on. It may only be so because the wave does not
        // stand together where the scalar is made: the branches on lane masks
        // are taken by the wave first, and it is looked at again.
        if (needed && d < st.wave_any.size() && st.wave_any[d] >= 0) out.push_back(d);
    }
    return out;
}

std::vector<Loop> loops_of(const ir::Program& p, const structure::Structured& st) {
    const size_t n = p.blocks.size();
    const std::vector<size_t> order = ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(n, SIZE_MAX);
    for (size_t k = 0; k < order.size(); ++k) index[order[k]] = k;
    const std::vector<size_t> idom = ir::idoms(p.blocks, order, index);
    const auto dominates = [&](size_t a, size_t b) {
        for (;;) {
            if (a == b) return true;
            const size_t d = b < idom.size() ? idom[b] : SIZE_MAX;
            if (d == b || d == SIZE_MAX) return false;
            b = d;
        }
    };
    const auto reached = [&](size_t b) { return index[b] != SIZE_MAX; };
    std::vector<Loop> loops;
    for (const size_t h : order) {
        std::vector<size_t> work;
        for (const size_t q : p.blocks[h].preds)
            if (reached(q) && dominates(h, q)) work.push_back(q);
        if (work.empty()) continue;
        Loop lp;
        lp.header = h;
        lp.blocks.assign(n, false);
        lp.blocks[h] = true;
        while (!work.empty()) {
            const size_t b = work.back();
            work.pop_back();
            if (lp.blocks[b]) continue;
            lp.blocks[b] = true;
            for (const size_t q : p.blocks[b].preds)
                if (reached(q)) work.push_back(q);
        }
        for (size_t b = 0; b < n; ++b) {
            if (!lp.blocks[b] || st.exits[b].kind != ir::ExitKind::Branch) continue;
            if (!lp.blocks[st.exits[b].taken] || !lp.blocks[st.exits[b].not_taken]) lp.exits.push_back(b);
        }
        loops.push_back(std::move(lp));
    }
    return loops;
}

std::optional<Alike> find(const ir::Program& p, const structure::Structured& st, const std::vector<Value>& own_reads) {
    const size_t n = p.blocks.size();
    auto regions = branch_regions(st, true);
    if (!regions) return std::nullopt;
    const std::vector<size_t> order = ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(n, SIZE_MAX);
    for (size_t k = 0; k < order.size(); ++k) index[order[k]] = k;
    const std::vector<size_t> idom = ir::idoms(p.blocks, order, index);
    const auto dominates = [&](size_t a, size_t b) {
        for (;;) {
            if (a == b) return true;
            const size_t d = b < idom.size() ? idom[b] : SIZE_MAX;
            if (d == b || d == SIZE_MAX) return false;
            b = d;
        }
    };
    const auto succ = [&](size_t b) -> std::vector<size_t> {
        const auto& e = st.exits[b];
        switch (e.kind) {
            case ir::ExitKind::Jump:
                return {e.taken};
            case ir::ExitKind::Branch:
                return {e.taken, e.not_taken};
            default:
                return {};
        }
    };
    const auto reached = [&](size_t b) { return index[b] != SIZE_MAX; };
    std::vector<Loop> loops = loops_of(p, st);
    std::vector<std::vector<size_t>> inside(n);
    for (size_t b = 0; b < n; ++b)
        for (size_t l = 0; l < loops.size(); ++l)
            if (loops[l].blocks[b]) inside[b].push_back(l);
    // ---- the blocks between a join and its dominator ----
    // (from the dominator on without passing the join, and from which the
    // join is reached without passing the dominator: where the lanes
    // arriving at the join may have parted)
    const auto between = [&](size_t b) {
        std::vector<size_t> out;
        const size_t d = idom[b];
        if (d == SIZE_MAX || d == b) return out;
        std::vector<bool> fwd(n, false), back(n, false);
        std::vector<size_t> work{d};
        while (!work.empty()) {
            const size_t x = work.back();
            work.pop_back();
            if (fwd[x] || x == b) continue;
            fwd[x] = true;
            for (const size_t t : succ(x)) work.push_back(t);
        }
        work = p.blocks[b].preds;
        while (!work.empty()) {
            const size_t x = work.back();
            work.pop_back();
            if (back[x] || !reached(x)) continue;
            back[x] = true;
            if (x != d)
                for (const size_t q : p.blocks[x].preds) work.push_back(q);
        }
        for (size_t x = 0; x < n; ++x)
            if (fwd[x] && back[x]) out.push_back(x);
        return out;
    };
    std::unordered_map<size_t, std::vector<size_t>> joins;
    for (size_t b = 0; b < n; ++b)
        if (reached(b) && !p.blocks[b].phis.empty()) joins[b] = between(b);
    // ---- everything alike until a rule says otherwise ----
    const StIndex ix(st);
    Alike a;
    for (const auto& [reg, v] : p.inputs) {
        // (the wave's scalars on entry; not the lanes' thread ids)
        if (ir::is_s(reg) && !exec_reg(reg)) a.same.insert(v);
    }
    std::vector<std::map<size_t, wave::Section>> sections;
    sections.reserve(n);
    for (size_t b = 0; b < n; ++b) sections.push_back(wave::sections(p, b));
    for (size_t b = 0; b < n; ++b) {
        const auto& block = p.blocks[b];
        for (const auto& phi : block.phis) {
            a.def[phi.value] = b;
            if (reached(b) && !exec_reg(phi.reg) && !ix.is_mask(phi.value)) a.same.insert(phi.value);
        }
        for (const auto& inst : block.insts) {
            for (const auto& [reg, w] : inst.writes) {
                a.def[w] = b;
                // A lane mask is no number. One a compare wrote stands for the
                // lanes' own bits of the compare, alike when what it compares is.
                const bool compare = inst.fields.form == VICIOUS_GFX10_F_VALU && ir::is_s(reg) && ix.is_mask(w);
                if (reached(b) && (compare || !ix.is_mask(w)) && !exec_reg(reg)) a.same.insert(w);
            }
        }
    }
    a.left_together.assign(loops.size(), true);
    a.loops = std::move(loops);
    a.inside = std::move(inside);
    a.together.assign(n, true);
    a.regions = std::move(*regions);
    a.all.assign(n, true);
    std::unordered_map<Bool, std::vector<Atom>> supports;
    const BoolAlike bool_alike = [&](const Alike& al, Bool b, size_t at) {
        const auto [asked, fresh] = supports.try_emplace(b);
        if (fresh) asked->second = st.bools.support(b);
        for (const Atom& atom : asked->second) {
            if (atom.kind != AtomKind::Uniform && atom.kind != AtomKind::Lane) return false;
            if (!al.holds(atom.a, at)) return false;
        }
        return true;
    };
    // (what is struck is struck at once: a round carries it as far as the
    // blocks' order goes, and every rule only ever loses by it)
    for (;;) {
        // the branches the whole wave takes one way, and where it stands
        // together
        std::vector<bool> together(n, true);
        for (size_t b = 0; b < n; ++b) {
            const auto& e = st.exits[b];
            if (e.kind != ir::ExitKind::Branch) continue;
            together[b] = std::find(st.wide.begin(), st.wide.end(), b) != st.wide.end() || bool_alike(a, e.when, b);
        }
        a.together = std::move(together);
        for (size_t l = 0; l < a.loops.size(); ++l) {
            bool left = true;
            for (const size_t e : a.loops[l].exits) left = left && a.together[e];
            a.left_together[l] = left;
        }
        std::vector<bool> all(n, true);
        for (const auto& [d, region] : a.regions)
            if (!a.together[d])
                for (size_t b = 0; b < n; ++b)
                    if (region[b]) all[b] = false;
        a.all = std::move(all);
        bool struck = false;
        const auto strike = [&](Value v) { struck |= a.same.erase(v) != 0; };
        for (const size_t b : order) {
            const auto& block = p.blocks[b];
            // joins: every lane arrives by the same edge, with a value alike on it
            if (!block.phis.empty()) {
                const Loop* lo = nullptr;
                for (const auto& l : a.loops)
                    if (l.header == b) {
                        lo = &l;
                        break;
                    }
                size_t latches = 0, reached_preds = 0;
                for (const size_t q : block.preds) {
                    if (!reached(q)) continue;
                    ++reached_preds;
                    if (dominates(b, q)) ++latches;
                }
                const std::vector<size_t>& jb = joins.at(b);
                bool arrive;
                if (lo) {
                    const size_t entries = reached_preds - latches;
                    bool inner = latches <= 1;
                    if (!inner) {
                        inner = true;
                        for (size_t x = 0; x < n && inner; ++x) inner = !lo->blocks[x] || a.together[x];
                    }
                    bool outer = entries <= 1;
                    if (!outer) {
                        outer = true;
                        for (const size_t x : jb) outer = outer && (lo->blocks[x] || a.together[x]);
                    }
                    arrive = inner && outer;
                } else {
                    arrive = true;
                    for (const size_t x : jb) arrive = arrive && a.together[x];
                }
                for (const auto& phi : block.phis) {
                    if (!a.same.contains(phi.value)) continue;
                    bool ok = arrive;
                    for (size_t k = 0; k < block.preds.size() && k < phi.args.size() && ok; ++k)
                        ok = !reached(block.preds[k]) || a.holds(phi.args[k], block.preds[k]);
                    if (!ok) strike(phi.value);
                }
            }
            for (size_t i = 0; i < block.insts.size(); ++i) {
                const ir::Inst& inst = block.insts[i];
                bool any = false;
                for (const auto& w : inst.writes) any = any || a.same.contains(w.second);
                if (!any) continue;
                // inside a whole-wave section: by what the simulation found the
                // value to be
                const wave::Section* sec = nullptr;
                for (const auto& [s, se] : sections[b])
                    if (i > s && i < se.end) {
                        sec = &se;
                        break;
                    }
                if (sec) {
                    for (const auto& [reg, w] : inst.writes) {
                        bool ok = false;
                        const auto it = sec->shapes.find(w);
                        if (it != sec->shapes.end()) {
                            switch (it->second.kind) {
                                case wave::Shape::K:
                                    ok = true;
                                    break;
                                case wave::Shape::Value:
                                    ok = a.holds(it->second.a, b);
                                    break;
                                // a reduction over the wave: the halves exchange
                                // it where both stand
                                case wave::Shape::Active:
                                case wave::Shape::ActiveF64:
                                    ok = a.all[b];
                                    break;
                                default:
                                    ok = false;
                            }
                        }
                        if (!ok) strike(w);
                    }
                    continue;
                }
                const auto [numbers, bits] = rule(p, st, ix, a, b, i, inst, own_reads, bool_alike);
                for (const auto& [reg, w] : inst.writes) {
                    const bool compare = inst.fields.form == VICIOUS_GFX10_F_VALU && ir::is_s(reg) && ix.is_mask(w);
                    const bool ok = compare ? bits : numbers;
                    if (!ok) strike(w);
                }
            }
        }
        if (!struck) return a;
    }
}

}  // namespace vicious::shader::emit::alike
