// The lowering's analyses of a structured program: rounding modes, lane
// regions, whole blocks, values made the same in every lane, and the wave's
// own numbers (see lower.h).
#include <algorithm>

#include "shader/emit/by_hash.h"
#include "shader/emit/lower.h"
#include "shader/emit/wave.h"

namespace vicious::shader::emit {

namespace {

using ir::Operand;
using Sites = std::vector<std::pair<size_t, size_t>>;

// Post-dominators as bitsets, a virtual exit after every End.
std::vector<std::vector<uint64_t>> post_dominators(const std::vector<std::vector<size_t>>& succ, bool own_bit_on_end) {
    const size_t n = succ.size(), words = (n + 63) / 64;
    const std::vector<uint64_t> full(words, ~uint64_t(0));
    std::vector<std::vector<uint64_t>> pdom(n);
    for (size_t b = 0; b < n; ++b) {
        if (succ[b].empty()) {
            pdom[b].assign(words, 0);
            pdom[b][b / 64] |= uint64_t(1) << (b % 64);
        } else {
            pdom[b] = full;
            if (own_bit_on_end) pdom[b][b / 64] |= uint64_t(1) << (b % 64);
        }
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t b = n; b-- > 0;) {
            if (succ[b].empty()) continue;
            std::vector<uint64_t> v = full;
            for (size_t t : succ[b])
                for (size_t w = 0; w < words; ++w) v[w] &= pdom[t][w];
            v[b / 64] |= uint64_t(1) << (b % 64);
            if (v != pdom[b]) {
                pdom[b] = std::move(v);
                changed = true;
            }
        }
    }
    return pdom;
}

bool bit(const std::vector<uint64_t>& v, size_t b) { return (v[b / 64] >> (b % 64) & 1) == 1; }

bool all_uniform(const Structured& st, Bool when) {
    for (const Atom& a : st.bools.support(when))
        if (a.kind != AtomKind::Uniform) return false;
    return true;
}

}  // namespace

std::vector<size_t> succ_of(const Structured& st, size_t b) {
    const LaneExit& e = st.exits[b];
    switch (e.kind) {
    case ir::ExitKind::Jump: return {e.taken};
    case ir::ExitKind::Branch: return {e.taken, e.not_taken};
    default: return {};
    }
}

std::vector<Value> atom_values(const Atom& a) {
    switch (a.kind) {
    case AtomKind::Opaque:
        if (a.b != a.a) return {a.a, a.b};
        return {a.a};
    case AtomKind::Constant: return {};
    default: return {a.a};
    }
}

StIndex::StIndex(const Structured& st) {
    for (const auto& [v, b] : st.masks) masks.emplace(v, b);
    for (const auto& [hi, lo] : st.highs) highs.emplace(hi, lo);
    for (const auto& [v, b] : st.scc_some) scc_some.emplace(v, b);
}

Switches& switches() {
    thread_local Switches s;
    return s;
}
std::vector<size_t>& needs() {
    thread_local std::vector<size_t> n;
    return n;
}
std::array<uint32_t, 2>& live_quads() {
    thread_local std::array<uint32_t, 2> q{};
    return q;
}

std::optional<uint8_t> round16_after(const ir::Inst& inst, std::optional<uint8_t> mode) {
    const auto& f = inst.fields;
    if (inst.name == "s_round_mode" && f.form == VICIOUS_GFX10_F_SOPP) return uint8_t(f.imm >> 2 & 3);
    if ((inst.name == "s_setreg_imm32_b32" || inst.name == "s_setreg_b32") && f.form == VICIOUS_GFX10_F_SOP &&
        f.has_imm) {
        const uint32_t h = f.imm;
        const uint32_t id = h & 0x3F, off = h >> 6 & 0x1F, size = (h >> 11 & 0x1F) + 1;
        // (register 1 is MODE; a write that misses bits 3:2 leaves them)
        if (id != 1 || off >= 4 || off + size <= 2) return mode;
        if (f.list_len > 0 && is_literal(f.list[0]) && off <= 2 && off + size >= 4)
            return uint8_t(f.list[0].value >> (2 - off) & 3);
        return std::nullopt;
    }
    return mode;
}

std::vector<std::optional<uint8_t>> round16(const Program& p) {
    // nullopt: not reached yet; a value: the mode (itself nullopt: not known).
    std::vector<std::optional<std::optional<uint8_t>>> entry(p.blocks.size());
    entry[0] = std::optional<uint8_t>(uint8_t(0));
    const auto order = ir::reverse_postorder(p.blocks);
    while (true) {
        bool changed = false;
        for (size_t b : order) {
            if (!entry[b]) continue;
            std::optional<uint8_t> m = *entry[b];
            for (const auto& inst : p.blocks[b].insts) m = round16_after(inst, m);
            for (size_t s : p.blocks[b].exit.successors()) {
                std::optional<std::optional<uint8_t>> now;
                if (!entry[s]) now = m;
                else if (*entry[s] == m) continue;
                else now = std::optional<uint8_t>{};
                if (entry[s] != now) {
                    entry[s] = now;
                    changed = true;
                }
            }
        }
        if (!changed) {
            std::vector<std::optional<uint8_t>> out;
            out.reserve(entry.size());
            for (const auto& e : entry) out.push_back(e ? *e : std::nullopt);
            return out;
        }
    }
}

std::optional<std::vector<bool>> all_lane_blocks(const Structured& st) {
    const size_t n = st.exits.size();
    std::vector<bool> all(n, true);
    const auto regions = lane_regions(st);
    if (!regions) return std::nullopt;
    for (const auto& [d, region] : *regions)
        for (size_t b = 0; b < n; ++b)
            if (region[b]) all[b] = false;
    return all;
}

std::optional<std::vector<std::pair<size_t, std::vector<bool>>>> lane_regions(const Structured& st) {
    return branch_regions(st, false);
}

std::optional<std::vector<std::pair<size_t, std::vector<bool>>>> branch_regions(const Structured& st, bool every) {
    const size_t n = st.exits.size();
    std::vector<std::vector<size_t>> succ(n);
    for (size_t b = 0; b < n; ++b) {
        const LaneExit& e = st.exits[b];
        if (e.kind == ir::ExitKind::Indirect) return std::nullopt;
        succ[b] = succ_of(st, b);
    }
    const auto pdom = post_dominators(succ, false);
    std::vector<std::pair<size_t, std::vector<bool>>> regions;
    for (size_t d = 0; d < n; ++d) {
        const LaneExit& e = st.exits[d];
        if (e.kind != ir::ExitKind::Branch) continue;
        if (!every && (is_wide(st, d) || all_uniform(st, e.when))) continue;  // all lanes go the same way
        // blocks reachable from the lane branch that do not post-dominate it
        const bool own = switches().console_branches;
        std::vector<bool> seen(n, false);
        std::vector<size_t> stack = succ[d];
        while (!stack.empty()) {
            const size_t b = stack.back();
            stack.pop_back();
            if (seen[b] || (!(own && b == d) && bit(pdom[d], b))) continue;
            seen[b] = true;
            stack.insert(stack.end(), succ[b].begin(), succ[b].end());
        }
        // A branch reached again that way closes a loop the lanes go around
        // on their own; the side the console's wave takes when one lane asks
        // decides what else is not whole.
        if (own && seen[d]) {
            seen[d] = true;
            auto reach = [&](size_t from, const std::vector<bool>* inside, bool back) {
                std::vector<bool> r(n, false);
                std::vector<size_t> st2{from};
                while (!st2.empty()) {
                    const size_t b = st2.back();
                    st2.pop_back();
                    const bool was = r[b];
                    r[b] = true;
                    if (was || (inside && !(*inside)[b])) continue;
                    if (back) {
                        for (size_t q = 0; q < n; ++q)
                            if (std::find(succ[q].begin(), succ[q].end(), b) != succ[q].end()) st2.push_back(q);
                    } else {
                        st2.insert(st2.end(), succ[b].begin(), succ[b].end());
                    }
                }
                return r;
            };
            std::vector<size_t> sides;
            const auto any = wave_any_of(st, d);
            if (any == true) sides = {e.taken};
            else if (any == false) sides = {e.not_taken};
            else sides = {e.taken, e.not_taken};
            const auto before = reach(d, nullptr, true);
            for (size_t side : sides) {
                if (seen[side] && reach(side, &seen, false)[d]) continue;  // the wave's side is the loop itself
                const auto after = reach(side, nullptr, false);
                for (size_t b = 0; b < n; ++b)
                    if (after[b] && before[b]) seen[b] = true;
            }
        }
        regions.emplace_back(d, std::move(seen));
    }
    return regions;
}

// Of the blocks `all`, those both halves of a console wave come to where each half is a wave of its own: a count,
// a first lane or a "some lane" is the half's then, and a branch on one sends the halves different ways.
std::vector<bool> both_halves(const Program& p, const Structured& st, std::vector<bool> all) {
    const auto regions = branch_regions(st, true);
    if (!regions) return std::vector<bool>(all.size(), false);
    const StIndex ix(st);
    std::unordered_set<Value> own;
    for (const auto& [v, some] : st.scc_some) own.insert(v);
    const auto parts = [&](size_t d) {
        if (is_wide(st, d)) return true;
        for (const Atom& a : st.bools.support(st.exits[d].when))
            for (const Value v : atom_values(a))
                if (a.kind != AtomKind::Uniform || own.contains(v)) return true;
        return false;
    };
    for (bool again = true; again;) {
        again = false;
        for (const auto& block : p.blocks)
            for (const auto& i : block.insts) {
                bool mine = ir::has(i.name, "readfirstlane") || ir::has(i.name, "readlane") || reads_mask_as_data(ix, i);
                for (const auto& [r, v] : i.reads) mine |= own.contains(v);
                if (!mine) continue;
                for (const auto& [r, v] : i.writes)
                    if ((is_s_reg(r) || r == ir::kScc) && !ix.is_mask(v)) again |= own.insert(v).second;
            }
        // A value joined behind such a branch, and one carried round a loop that ends on one.
        for (const auto& [d, region] : *regions) {
            const bool apart = parts(d);
            for (size_t b = 0; b < p.blocks.size(); ++b)
                for (const auto& phi : p.blocks[b].phis) {
                    bool mine = false;
                    for (const Value a : phi.args) mine |= own.contains(a);
                    if (apart)
                        for (const size_t q : p.blocks[b].preds) mine |= q == d || (q < region.size() && region[q]);
                    if (mine && !is_v(phi.reg) && !ix.is_mask(phi.value)) again |= own.insert(phi.value).second;
                }
        }
    }
    for (const auto& [d, region] : *regions) {
        if (!parts(d)) continue;
        for (size_t b = 0; b < all.size() && b < region.size(); ++b)
            if (region[b]) all[b] = false;
        // (the branch closes a loop: its own block comes round again)
        for (const size_t q : p.blocks[d].preds)
            if (q == d || (q < region.size() && region[q])) all[d] = false;
    }
    return all;
}

std::optional<std::vector<bool>> own_loop_tests(const Structured& st) {
    const size_t n = st.exits.size();
    std::vector<bool> tests(n, false);
    const auto regions = lane_regions(st);
    if (!regions) return std::nullopt;
    for (const auto& [d, region] : *regions) {
        // what the branch leads to: its region, and the blocks the region ends at
        std::vector<size_t> next;
        for (size_t b = 0; b < n; ++b)
            if (b == d || region[b])
                for (size_t s : succ_of(st, b)) next.push_back(s);
        const bool again = region[d] || std::find(next.begin(), next.end(), d) != next.end();
        bool rejoin = false;
        for (size_t b : next)
            if (b != d && !region[b]) rejoin = true;
        tests[d] = again && rejoin;
    }
    return tests;
}

std::optional<std::vector<bool>> quad_blocks(const Structured& st) {
    const size_t n = st.exits.size();
    auto by_quad = [&](size_t d, Bool when) {
        if (is_wide(st, d)) return true;
        for (const Atom& a : st.bools.support(when))
            if (a.kind != AtomKind::Uniform && a.kind != AtomKind::Quad && a.kind != AtomKind::QuadLive) return false;
        return true;
    };
    auto kill = [&](Bool when) {
        for (const Atom& a : st.bools.support(when))
            if (a.kind == AtomKind::QuadLive) return true;
        return false;
    };
    std::vector<std::vector<size_t>> succ(n);
    for (size_t b = 0; b < n; ++b) {
        const LaneExit& e = st.exits[b];
        switch (e.kind) {
        case ir::ExitKind::Jump: succ[b].push_back(e.taken); break;
        case ir::ExitKind::Branch:
            // (the way out of a kill: the side the lanes of a quad without a live lane take)
            if (by_quad(b, e.when) && kill(e.when)) {
                auto leaves = [&](size_t t) { return st.exits[t].kind == ir::ExitKind::End; };
                const bool lt = leaves(e.taken), ln = leaves(e.not_taken);
                if (lt && !ln) succ[b].push_back(e.not_taken);
                else if (!lt && ln) succ[b].push_back(e.taken);
                else succ[b] = {e.taken, e.not_taken};
            } else {
                succ[b] = {e.taken, e.not_taken};
            }
            break;
        case ir::ExitKind::End: break;
        case ir::ExitKind::Indirect: return std::nullopt;
        }
    }
    const auto pdom = post_dominators(succ, true);
    std::vector<bool> whole(n, true);
    for (size_t d = 0; d < n; ++d) {
        const LaneExit& e = st.exits[d];
        if (e.kind != ir::ExitKind::Branch || by_quad(d, e.when)) continue;
        // the blocks reachable from the branch that do not post-dominate it
        std::vector<bool> seen(n, false);
        std::vector<size_t> stack = succ[d];
        while (!stack.empty()) {
            const size_t b = stack.back();
            stack.pop_back();
            if (seen[b] || bit(pdom[d], b)) continue;
            seen[b] = true;
            stack.insert(stack.end(), succ[b].begin(), succ[b].end());
        }
        for (size_t b = 0; b < n; ++b)
            if (seen[b]) whole[b] = false;
    }
    return whole;
}

std::optional<std::vector<std::pair<size_t, size_t>>> scalar_escapes(const Program& p, const Structured& st) {
    const StIndex ix(st);
    auto scalar = [&](Reg r, Value v) {
        if (is_s_reg(r)) {
            const uint8_t c = ir::number(r);
            return c != EXEC && c != EXEC + 1 && !ix.is_mask(v);
        }
        if (r == ir::kScc) return !ix.scc_some.contains(v);
        return false;
    };
    std::unordered_map<Value, size_t> def;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const auto& block = p.blocks[b];
        for (const auto& phi : block.phis)
            if (scalar(phi.reg, phi.value)) def[phi.value] = b;
        for (const auto& inst : block.insts)
            for (const auto& [r, w] : inst.writes)
                if (scalar(r, w)) def[w] = b;
    }
    std::vector<std::pair<size_t, size_t>> out;
    const auto regions = lane_regions(st);
    if (!regions) return std::nullopt;
    for (const auto& [d, region] : *regions) {
        auto inside = [&](size_t b) { return b < region.size() && region[b]; };
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            if (inside(b)) continue;
            const auto& block = p.blocks[b];
            for (const auto& phi : block.phis)
                // (a join outside the region takes what the region's edges bring)
                for (size_t q : block.preds)
                    if (inside(q) && scalar(phi.reg, phi.value)) out.emplace_back(p.blocks[q].offset, block.offset);
            for (const auto& inst : block.insts)
                for (const auto& [r, v] : inst.reads) {
                    const auto it = def.find(v);
                    if (it != def.end() && inside(it->second)) out.emplace_back(p.blocks[it->second].offset, block.offset);
                }
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::optional<std::vector<size_t>> branches_around(const Structured& st, const std::vector<size_t>& needs_) {
    std::vector<size_t> out;
    const auto regions = lane_regions(st);
    if (!regions) return std::nullopt;
    for (const auto& [d, region] : *regions) {
        bool any = false;
        for (size_t b : needs_) any |= b < region.size() && region[b];
        if (any) {
            if (!wave_any_of(st, d)) return std::nullopt;
            out.push_back(d);
        }
    }
    return out;
}

bool needs_every_lane(std::string_view what) {
    return ir::ends(what, "where not every lane runs") || what == MASK_ELSEWHERE;
}

std::vector<size_t> take_needs() { return std::exchange(needs(), {}); }
std::array<uint32_t, 2> take_live_quads() { return std::exchange(live_quads(), {}); }

void need(size_t block) {
    auto& n = needs();
    if (std::find(n.begin(), n.end(), block) == n.end()) n.push_back(block);
}

std::unordered_set<Value> lane_uniform(const Program& p, const Structured& st, const std::vector<bool>& all) {
    const StIndex ix(st);
    std::unordered_set<Value> same;
    for (size_t b : ir::reverse_postorder(p.blocks)) {
        const auto& block = p.blocks[b];
        bool whole = true;
        for (size_t q : block.preds) whole &= q < all.size() && all[q];
        for (const auto& phi : block.phis) {
            if (!is_v(phi.reg) || !whole) continue;
            bool every = true;
            for (Value a : phi.args) every &= same.contains(a);
            if (every) same.insert(phi.value);
        }
        for (size_t i = 0; i < block.insts.size(); ++i) {
            const auto& inst = block.insts[i];
            const std::string_view name = inst.name;
            const auto& f = inst.fields;
            if (!(f.form == VICIOUS_GFX10_F_VALU && f.dpp == VICIOUS_GFX10_DPP_NONE && !f.has_sdwa &&
                  !ir::starts(name, "v_mbcnt") && !ir::starts(name, "v_cmpx") && !ir::has(name, "lane") &&
                  !ir::starts(name, "v_div_fmas")))
                continue;
            if (guard_of(st, b, i)) continue;  // lanes outside EXEC keep another value
            // Whether an operand holds one value for the whole wave.
            auto one_value = [&](const Operand& op) {
                if (is_vector(op)) {
                    // every dword of the operand the instruction reads from that register on
                    bool any = false, ok = true;
                    for (const auto& [r, x] : inst.reads)
                        if (is_v(r) && ir::number(r) >= op.a) {
                            any = true;
                            ok &= same.contains(x);
                        }
                    return any && ok;
                }
                if (is_scalar(op) && op.a != NULL_) {
                    // a scalar is one value; a lane mask is not, unless a compare of such values
                    // made it (each of the operand's dwords)
                    const uint32_t n = op.b ? op.b : 1;
                    for (uint32_t d = 0; d < n; ++d) {
                        const auto x = read_of(inst, ir::S(static_cast<uint8_t>(op.a + d)));
                        if (x && ix.is_mask(*x) && !same.contains(*x)) return false;
                    }
                    return true;
                }
                // VCCZ, EXECZ, SCC, LDS_DIRECT and interpolation attributes differ by lane.
                if (is_const(op) && op.a >= 251 && op.a <= 254) return false;
                if (op.kind == VICIOUS_GFX10_OP_ATTR) return false;
                return true;
            };
            bool alike = true;
            for (uint32_t k = 0; k < f.list_len && alike; ++k) alike = one_value(f.list[k]);
            // An accumulator or a swap reads its destination too.
            const bool reads_dst = name == "v_fmac_f32" || name == "v_mac_f32" || name == "v_fmac_f16" ||
                                   name == "v_mac_f16" || name == "v_swap_b32" || name == "v_swap_b16" ||
                                   ir::starts(name, "v_dot");
            if (alike && reads_dst && ir::present(f.dst)) alike = one_value(f.dst);
            if (alike)
                for (const auto& [r, w] : inst.writes)
                    if (r != ir::kScc) same.insert(w);
        }
    }
    return same;
}

Made scalar_made(const Program& p, const Structured& st, const std::vector<bool>& all,
                 const std::vector<Value>& per_lane) {
    static constexpr std::string_view PLAIN[] = {
        "v_mov_b32", "v_add_f32", "v_sub_f32", "v_subrev_f32", "v_mul_f32", "v_mul_legacy_f32",
        "v_rcp_f32", "v_rcp_iflag_f32", "v_rsq_f32", "v_sqrt_f32", "v_max_f32", "v_min_f32",
        "v_fma_f32", "v_mad_f32", "v_mad_legacy_f32", "v_cvt_f32_u32", "v_cvt_f32_i32",
        "v_cvt_u32_f32", "v_cvt_i32_f32", "v_add_nc_u32", "v_sub_nc_u32", "v_subrev_nc_u32",
        "v_mul_lo_u32", "v_mul_hi_u32", "v_lshlrev_b32", "v_lshrrev_b32", "v_ashrrev_i32",
        "v_and_b32", "v_or_b32", "v_xor_b32", "v_not_b32", "v_lshl_add_u32", "v_add3_u32",
        "v_min_u32", "v_max_u32", "v_floor_f32", "v_trunc_f32", "v_rndne_f32", "v_ceil_f32",
        "v_cvt_f32_f16", "v_cvt_f32_ubyte0", "v_cvt_f32_ubyte1", "v_cvt_f32_ubyte2",
        "v_cvt_f32_ubyte3", "v_fma_mix_f32",
    };
    const size_t n = p.blocks.size();
    const StIndex ix(st);
    auto scalar = [](Reg r) {
        if (r == ir::kScc) return true;
        if (!is_s_reg(r)) return false;
        const uint8_t c = ir::number(r);
        return c != EXEC && c != EXEC + 1;
    };
    std::unordered_set<Value> tainted(per_lane.begin(), per_lane.end());
    std::unordered_map<Value, size_t> def;
    for (size_t b = 0; b < n; ++b) {
        for (const auto& phi : p.blocks[b].phis) def[phi.value] = b;
        for (const auto& inst : p.blocks[b].insts)
            for (const auto& w : inst.writes) def[w.second] = b;
    }
    bool changed = !tainted.empty();
    while (changed) {
        changed = false;
        for (const auto& block : p.blocks) {
            for (const auto& phi : block.phis) {
                if (!scalar(phi.reg)) continue;
                bool any = false;
                for (Value a : phi.args) any |= tainted.contains(a);
                if (any) changed |= tainted.insert(phi.value).second;
            }
            for (const auto& inst : block.insts) {
                bool any = false;
                for (const auto& [r, v] : inst.reads) any |= scalar(r) && tainted.contains(v);
                if (any)
                    for (const auto& [r, w] : inst.writes)
                        if (scalar(r)) changed |= tainted.insert(w).second;
            }
        }
    }
    auto onward = [&](size_t from, const Sites& walls) {
        std::vector<bool> seen(n, false);
        std::vector<size_t> stack;
        for (size_t s : p.blocks[from].exit.successors()) stack.push_back(s);
        while (!stack.empty()) {
            const size_t x = stack.back();
            stack.pop_back();
            const bool was = seen[x];
            seen[x] = true;
            bool wall = false;
            for (const auto& w : walls) wall |= w.first == x;
            if (!was && !wall)
                for (size_t s : p.blocks[x].exit.successors()) stack.push_back(s);
        }
        return seen;
    };
    structure::Bools bools = st.bools;
    auto covers = [&](const Sites& sites, std::pair<size_t, size_t> at) {
        const auto here = guard_of(st, at.first, at.second);
        for (const auto& [b, i] : sites) {
            const auto there = guard_of(st, b, i);
            if (!there) continue;  // no lane passed that write outside EXEC
            const Bool g = *there;
            if (there != here && !(here && bools.implies(*here, g)) && !bools.implies(st.reach[at.first], g))
                return false;
            if (b == at.first && i < at.second) continue;
            const auto after = onward(b, sites);
            for (const Atom& a : st.bools.support(g))
                for (Value v : atom_values(a)) {
                    const auto it = def.find(v);
                    if (it == def.end()) continue;
                    const size_t d = it->second;
                    bool wall = false;
                    for (const auto& w : sites) wall |= w.first == d;
                    if (after[d] && (d == at.first || (!wall && onward(d, sites)[at.first]))) return false;
                }
        }
        return true;
    };
    std::vector<std::map<size_t, wave::Section>> sections;
    sections.reserve(n);
    for (size_t b = 0; b < n; ++b) sections.push_back(wave::sections(p, b));
    std::unordered_map<Value, Sites> sites;
    Made out;
    const auto order = ir::reverse_postorder(p.blocks);
    changed = true;
    while (changed) {
        changed = false;
        for (size_t b : order) {
            const auto& block = p.blocks[b];
            for (const auto& phi : block.phis) {
                if (!is_v(phi.reg) || sites.contains(phi.value)) continue;
                bool whole = true;
                for (size_t q : block.preds) whole &= q < all.size() && all[q];
                bool known = true;
                for (Value a : phi.args) known &= sites.contains(a);
                if (!whole || !known) continue;
                Sites from;
                for (Value a : phi.args) from.insert(from.end(), sites[a].begin(), sites[a].end());
                std::sort(from.begin(), from.end());
                from.erase(std::unique(from.begin(), from.end()), from.end());
                sites[phi.value] = std::move(from);
                out.makes.insert(phi.value);
                changed = true;
            }
            for (size_t i = 0; i < block.insts.size(); ++i) {
                const auto& inst = block.insts[i];
                const std::string_view name = inst.name;
                bool in_section = false;
                for (const auto& [s, sec] : sections[b]) in_section |= i > s && i < sec.end;
                if (in_section) continue;
                auto made_at = [&](uint8_t reg) {
                    const auto y = read_of(inst, ir::V(reg));
                    if (!y) return false;
                    const auto it = sites.find(*y);
                    return it != sites.end() && covers(it->second, {b, i});
                };
                const auto& f = inst.fields;
                if (name == "v_readfirstlane_b32") {
                    if (f.form == VICIOUS_GFX10_F_VALU && f.list_len > 0 && is_vector(f.list[0]) && made_at(f.list[0].a))
                        changed |= out.reads.insert({b, i}).second;
                    continue;
                }
                if (out.evals.contains({b, i})) continue;
                bool skip = inst.writes.empty();
                for (const auto& [r, x] : inst.reads) skip |= scalar(r) && (tainted.contains(x) || ix.is_mask(x));
                for (const auto& [r, w] : inst.writes) skip |= !is_v(r);
                if (skip) continue;
                bool ok = false;
                if (f.form == VICIOUS_GFX10_F_VALU) {
                    ok = std::find(std::begin(PLAIN), std::end(PLAIN), name) != std::end(PLAIN) &&
                         f.dpp == VICIOUS_GFX10_DPP_NONE && !f.has_sdwa && inst.writes.size() == 1 &&
                         is_vector(f.dst) && f.dst.b == 1;
                    for (uint32_t k = 0; k < f.list_len && ok; ++k) {
                        const Operand& op = f.list[k];
                        if (is_vector(op)) ok = op.b == 1 && made_at(op.a);
                        else ok = is_scalar(op) || is_const(op) || is_literal(op);
                    }
                } else if (f.form == VICIOUS_GFX10_F_BUFFER) {
                    ok = ir::starts(name, "buffer_load_") && !f.lds && !f.tfe &&
                         (is_scalar(f.soffset) || is_const(f.soffset));
                    if (ok && is_vector(f.addr) && (f.offen || f.idxen))
                        for (uint8_t k = 0; k < f.addr.b && ok; ++k) ok = made_at(uint8_t(f.addr.a + k));
                } else if (f.form == VICIOUS_GFX10_F_IMAGE) {
                    ok = name == "image_load" || name == "image_load_mip";
                    for (uint32_t k = 0; k < f.list_len && ok; ++k) {
                        const Operand& op = f.list[k];
                        if (!is_vector(op)) {
                            ok = false;
                            break;
                        }
                        for (uint8_t j = 0; j < op.b && ok; ++j) ok = made_at(uint8_t(op.a + j));
                    }
                }
                if (ok) {
                    for (const auto& w : inst.writes) {
                        sites[w.second] = Sites{{b, i}};
                        out.makes.insert(w.second);
                    }
                    out.evals.insert({b, i});
                    changed = true;
                }
            }
        }
    }
    return out;
}

namespace {

// What a value is to the wave: plain, the first lane's number, a total over
// the wave, a sum over the lanes below, a reserved base, or mixed.
struct Wave {
    enum Kind : uint8_t { Plain, First, Total, Prefix, Base, Mixed };
    Kind kind = Plain;
    wave::Op op{};
    bool operator==(const Wave& o) const { return kind == o.kind && (kind != Total || op == o.op); }
};

constexpr Why FIRST = "a wave's first-lane number used as data";
constexpr Why TOTAL = "a count or sum over the wave used as data";
constexpr Why PREFIX = "a count or sum over the lanes below used without a reserved base";
constexpr Why MIXED = "a value that depends on the wave on some paths only";
constexpr Why EFFECT = "a write by the wave's first lane other than its reservation";

using Kinds = std::unordered_map<Value, Wave>;

Wave of(const Kinds& kind, std::optional<Value> v) {
    if (!v) return {};
    const auto it = kind.find(*v);
    return it == kind.end() ? Wave{} : it->second;
}
void put(Kinds& kind, Value v, Wave k) {
    if (k.kind == Wave::Plain) kind.erase(v);
    else kind[v] = k;
}
bool wild(Wave k) { return k.kind != Wave::Plain && k.kind != Wave::Base; }
Why why_of(Wave k) {
    switch (k.kind) {
    case Wave::First: return FIRST;
    case Wave::Total: return TOTAL;
    case Wave::Prefix: return PREFIX;
    default: return MIXED;
    }
}

}  // namespace

std::optional<std::pair<size_t, Why>> wave_local(const Program& p, const Structured& st) {
    const StIndex ix(st);
    const bool lds_counter = by_hash::current_lowering().own_barriers.has_value();
    auto first_mask = [&](const std::unordered_set<Value>& firsts, std::optional<Value> m) {
        if (!m) return false;
        const auto it = ix.masks.find(*m);
        if (it == ix.masks.end()) return false;
        for (const Atom& a : st.bools.support(it->second))
            if (a.kind == AtomKind::Lane && firsts.contains(a.a)) return true;
        return false;
    };
    const Wave plain{}, mixed{Wave::Mixed}, base{Wave::Base}, prefix{Wave::Prefix}, first{Wave::First};
    const Wave sum_u{Wave::Total, wave::Op::AddU};
    // The kind of what `inst` writes, and whether it is the wave's reservation.
    auto step = [&](const ir::Inst& inst, const Kinds& kind, std::unordered_set<Value>& firsts) -> std::pair<Wave, bool> {
        const std::string_view name = inst.name;
        const auto& f = inst.fields;
        auto val = [&](const Operand& op) -> std::optional<Value> {
            if (is_vector(op)) return read_of(inst, ir::V(op.a));
            if (is_scalar(op) && op.a != NULL_) return read_of(inst, ir::S(op.a));
            return std::nullopt;
        };
        std::vector<Operand> ops;
        if (f.form == VICIOUS_GFX10_F_VALU) {
            ops.assign(f.list, f.list + f.list_len);
        } else if (f.form == VICIOUS_GFX10_F_SOP) {
            ops.assign(f.list, f.list + f.list_len);
            if ((name == "s_addk_i32" || name == "s_mulk_i32") && ir::present(f.dst)) ops.push_back(f.dst);
        } else if (f.form == VICIOUS_GFX10_F_BUFFER && (ir::has(name, "_atomic_") || ir::has(name, "_store_"))) {
            if (ir::present(f.data)) ops.push_back(f.data);
        } else if (f.form == VICIOUS_GFX10_F_DS && name == "ds_add_rtn_u32" && lds_counter) {
            ops.assign(f.list, f.list + f.list_len);
        }
        std::vector<Wave> kinds;
        std::vector<Value> named;
        for (const Operand& o : ops) {
            const auto v = val(o);
            kinds.push_back(of(kind, v));
            if (v) named.push_back(*v);
        }
        for (const auto& [r, v] : inst.reads) {
            bool kept = false;
            if (is_v(r))
                for (const auto& w : inst.writes) kept |= w.first == r;
            const bool exec = is_s_reg(r) && (ir::number(r) == EXEC || ir::number(r) == EXEC + 1);
            if (exec || kept || std::find(named.begin(), named.end(), v) != named.end()) continue;
            const Wave k = of(kind, v);
            if (wild(k)) throw Refused{why_of(k)};
        }
        Wave w = mixed;
        for (const Wave& k : kinds)
            if (wild(k)) {
                w = k;
                break;
            }
        auto sum = [&](Wave k) { return k == sum_u; };
        auto is_mask_op = [&](const Operand& o) {
            const auto v = val(o);
            return v && ix.is_mask(*v);
        };
        bool reserved = false;
        bool any_wild = false;
        for (const Wave& k : kinds) any_wild |= wild(k);
        const size_t nk = kinds.size();
        Wave out;
        if ((name == "s_ff1_i32_b64" || name == "s_ff1_i32_b32") && !ops.empty() && is_mask_op(ops[0])) {
            out = first;
        } else if ((name == "s_bcnt1_i32_b64" || name == "s_bcnt1_i32_b32") && !ops.empty() && is_mask_op(ops[0])) {
            out = sum_u;
        } else if ((name == "v_mbcnt_lo_u32_b32" || name == "v_mbcnt_hi_u32_b32") && nk == 2) {
            const bool s0 = is_scalar(ops[0]);
            const Wave b = kinds[1];
            if (b == prefix || (s0 && (b == plain || b == base))) out = prefix;
            else if (!s0 && (b == plain || b == base)) out = plain;
            else throw Refused{why_of(b)};
        } else if (!any_wild) {
            const bool derives = f.form == VICIOUS_GFX10_F_VALU || f.form == VICIOUS_GFX10_F_SOP;
            out = derives && std::find(kinds.begin(), kinds.end(), base) != kinds.end() ? base : plain;
        } else if ((name == "v_mov_b32" || name == "s_mov_b32") && nk == 1) {
            out = kinds[0];
        } else if ((name == "v_cmp_eq_i32" || name == "v_cmp_eq_u32" || name == "v_cmpx_eq_i32" ||
                    name == "v_cmpx_eq_u32") &&
                   nk == 2) {
            const Operand* lane;
            if (kinds[0] == first && !wild(kinds[1])) lane = &ops[1];
            else if (kinds[1] == first && !wild(kinds[0])) lane = &ops[0];
            else throw Refused{why_of(w)};
            if (!is_vector(*lane)) throw Refused{FIRST};
            std::optional<Value> mask;
            if (ir::starts(name, "v_cmpx")) mask = write_of(inst, ir::S(EXEC));
            else if (f.form == VICIOUS_GFX10_F_VALU && is_scalar(f.dst)) mask = write_of(inst, ir::S(f.dst.a));
            if (mask) firsts.insert(*mask);
            out = plain;
        } else if ((name == "v_add_nc_u32" || name == "s_add_i32") && nk == 2) {
            const Wave a = kinds[0], b = kinds[1];
            if ((a == prefix && b == base) || (a == base && b == prefix)) out = base;
            else if ((a == prefix && (b == plain || b == prefix)) || (a == plain && b == prefix)) out = prefix;
            else if (sum(a) && sum(b)) out = a;
            else throw Refused{why_of(w)};
        } else if ((name == "v_sub_nc_u32" || name == "s_sub_i32") && nk == 2) {
            const Wave a = kinds[0], b = kinds[1];
            if (a == base && b == prefix) out = base;
            else if (a == prefix && b == plain) out = prefix;
            else if (a == plain && sum(b) && is_const(ops[0]) && ops[0].a == 128) out = b;
            else throw Refused{why_of(w)};
        } else if ((name == "s_mul_i32" || name == "v_mul_lo_u32" || name == "v_mul_u32_u24") && nk == 2) {
            const Wave a = kinds[0], b = kinds[1];
            std::optional<Wave> x;
            if (b == plain) x = a;
            else if (a == plain) x = b;
            if (x && (sum(*x) || *x == prefix)) out = *x;
            else throw Refused{why_of(w)};
        } else if (name == "s_lshl_b32" && nk == 2 && kinds[1] == plain && (sum(kinds[0]) || kinds[0] == prefix)) {
            out = kinds[0];
        } else if (name == "v_lshlrev_b32" && nk == 2 && kinds[0] == plain && (sum(kinds[1]) || kinds[1] == prefix)) {
            out = kinds[1];
        } else if (name == "v_lshl_add_u32" && nk == 3 && kinds[0] == prefix && kinds[1] == plain && !wild(kinds[2])) {
            out = kinds[2] == base ? base : prefix;
        } else if (name == "v_mad_u32_u24" && nk == 3 &&
                   ((kinds[0] == prefix && kinds[1] == plain) || (kinds[0] == plain && kinds[1] == prefix)) &&
                   !wild(kinds[2])) {
            out = kinds[2] == base ? base : prefix;
        } else if (name == "ds_add_rtn_u32" && nk == 1 && kinds[0] == sum_u && lds_counter) {
            if (!first_mask(firsts, read_of(inst, ir::S(EXEC)))) throw Refused{TOTAL};
            reserved = true;
            out = base;
        } else if (nk == 1 && kinds[0].kind == Wave::Total && ir::has(name, "_atomic_")) {
            std::string_view want;
            switch (kinds[0].op) {
            case wave::Op::AddU: want = "buffer_atomic_add"; break;
            case wave::Op::MinU: want = "buffer_atomic_umin"; break;
            case wave::Op::MaxU: want = "buffer_atomic_umax"; break;
            case wave::Op::MinI: want = "buffer_atomic_smin"; break;
            case wave::Op::MaxI: want = "buffer_atomic_smax"; break;
            case wave::Op::Or: want = "buffer_atomic_or"; break;
            case wave::Op::And: want = "buffer_atomic_and"; break;
            case wave::Op::Xor: want = "buffer_atomic_xor"; break;
            default: want = ""; break;
            }
            if (name != want || !first_mask(firsts, read_of(inst, ir::S(EXEC)))) throw Refused{TOTAL};
            reserved = true;
            out = base;
        } else {
            throw Refused{why_of(w)};
        }
        return {out, reserved};
    };
    std::vector<std::map<size_t, wave::Section>> sections;
    for (size_t b = 0; b < p.blocks.size(); ++b) sections.push_back(wave::sections(p, b));
    const auto order = ir::reverse_postorder(p.blocks);
    using Own = std::unordered_map<Value, std::pair<size_t, Bool>>;
    auto pass = [&](Kinds& kind, std::unordered_set<Value>& firsts, bool check) -> std::optional<std::pair<size_t, Why>> {
        Own own;
        for (size_t b : order) {
            const auto& block = p.blocks[b];
            for (const auto& phi : block.phis) {
                Wave k = plain;
                for (size_t n = 0; n < phi.args.size(); ++n) {
                    const Wave x = of(kind, phi.args[n]);
                    if (n == 0) k = x;
                    else if (k == x) {
                    } else if (k == plain && (x == base || x == prefix)) k = x;
                    else if ((k == base || k == prefix) && x == plain) {
                    } else k = mixed;
                }
                put(kind, phi.value, k);
            }
            for (size_t i = 0; i < block.insts.size(); ++i) {
                const auto& inst = block.insts[i];
                const wave::Section* sec = nullptr;
                for (const auto& [s, se] : sections[b])
                    if (i > s && i < se.end) {
                        sec = &se;
                        break;
                    }
                if (sec) {
                    for (const auto& [r, w] : inst.writes) {
                        Wave k = mixed;
                        const auto it = sec->shapes.find(w);
                        if (it != sec->shapes.end()) {
                            const wave::Shape& sh = it->second;
                            switch (sh.kind) {
                            case wave::Shape::K: k = plain; break;
                            case wave::Shape::Value: k = of(kind, sh.a); break;
                            case wave::Shape::Masked: k = of(kind, sh.a); break;
                            case wave::Shape::Active: {
                                const Wave s = of(kind, sh.a);
                                const Wave tot{Wave::Total, sh.op};
                                if (s == plain || s == base) k = tot;
                                else if (s == tot && first_mask(firsts, sh.b)) k = tot;
                                else k = mixed;
                                break;
                            }
                            case wave::Shape::Prefix:
                                if (sh.op == wave::Op::AddU) {
                                    const Wave s = of(kind, sh.a);
                                    if (s == plain || s == base) k = prefix;
                                    else if (s == sum_u && first_mask(firsts, sh.b)) k = prefix;
                                    else k = mixed;
                                }
                                break;
                            default: break;
                            }
                        }
                        put(kind, w, k);
                    }
                    continue;
                }
                const std::string_view name = inst.name;
                if (ir::starts(name, "s_cbranch")) continue;  // with the block's exit, below
                std::vector<Value> held;
                if (const auto g = guard_of(st, b, i)) {
                    for (const auto& [r, v] : inst.reads) {
                        const auto o = own.find(v);
                        const auto kk = kind.find(v);
                        if (o != own.end() && o->second == std::pair{b, *g} && kk != kind.end() && kk->second == mixed)
                            held.push_back(v);
                    }
                }
                for (Value v : held) kind.erase(v);
                std::optional<std::pair<Wave, bool>> stepped;
                Why why = nullptr;
                try {
                    stepped = step(inst, kind, firsts);
                } catch (const Refused& r) {
                    why = r.why;
                }
                for (Value v : held) kind[v] = mixed;
                Wave k = mixed;
                bool reserved = false;
                if (stepped) {
                    k = stepped->first;
                    reserved = stepped->second;
                } else if (check) {
                    return std::pair{inst.machine.offset, why};
                }
                const auto& f = inst.fields;
                const bool effect =
                    f.form == VICIOUS_GFX10_F_EXP || (f.form == VICIOUS_GFX10_F_FLAT && !ir::starts(name, "global_load_")) ||
                    ir::has(name, "store") || ir::has(name, "atomic") ||
                    (f.form == VICIOUS_GFX10_F_DS &&
                     !(ir::starts(name, "ds_read") || ir::starts(name, "ds_swizzle") || ir::has(name, "permute")));
                if (check && effect && !reserved && first_mask(firsts, read_of(inst, ir::S(EXEC))))
                    return std::pair{inst.machine.offset, EFFECT};
                const auto guard = guard_of(st, b, i);
                for (const auto& [r, w] : inst.writes) {
                    Wave kw = k;
                    if (r == ir::kScc && !ir::starts(name, "s_bcnt1")) kw = wild(k) ? mixed : plain;
                    if (guard && is_v(r) && kw == plain) {
                        const auto old = read_of(inst, r);
                        const Wave was = of(kind, old);
                        if (was.kind == Wave::First || was.kind == Wave::Total || was.kind == Wave::Prefix ||
                            (was == mixed && old && own.contains(*old))) {
                            kw = mixed;
                            own[w] = {b, *guard};
                        }
                    }
                    put(kind, w, kw);
                }
            }
            if (check && !block.insts.empty()) {
                const auto& last = block.insts.back();
                if (ir::starts(last.name, "s_cbranch_scc")) {
                    const auto scc = read_of(last, ir::kScc);
                    if (scc && wild(of(kind, *scc))) {
                        bool own_branch = false;
                        const LaneExit& e = st.exits[b];
                        if (e.kind == ir::ExitKind::Branch) {
                            own_branch = true;
                            for (const Atom& a : st.bools.support(e.when))
                                if (a.kind == AtomKind::Uniform && a.a == *scc) own_branch = false;
                        }
                        if (!own_branch) return std::pair{last.machine.offset, TOTAL};
                    }
                }
            }
        }
        return std::nullopt;
    };
    Kinds kind;
    std::unordered_set<Value> firsts;
    bool settled = false;
    for (int round = 0; round < 16; ++round) {
        const Kinds before = kind;
        const size_t before_firsts = firsts.size();
        if (auto e = pass(kind, firsts, false)) return e;
        if (before == kind && before_firsts == firsts.size()) {
            settled = true;
            break;
        }
    }
    if (!settled) return std::pair{size_t(0), MIXED};
    return pass(kind, firsts, true);
}

}  // namespace vicious::shader::emit
