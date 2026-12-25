// The count plan of a mesh program (meshexact.h).
#include "shader/emit/meshexact.h"

#include <array>
#include <unordered_map>
#include <utility>
#include <vector>

#include "shader/gfx10/isa.h"

namespace vicious::shader::emit::meshexact {
namespace {

using ir::Value;
using Site = std::pair<size_t, size_t>;

// The blocks reached from `from` without entering `avoid` (`from` itself
// counts unless it is `avoid`).
std::vector<bool> reached(const ir::Program& p, size_t from, size_t avoid) {
    std::vector<bool> seen(p.blocks.size(), false);
    if (from == avoid) return seen;
    std::vector<size_t> stack{from};
    seen[from] = true;
    while (!stack.empty()) {
        const size_t b = stack.back();
        stack.pop_back();
        for (const size_t s : p.blocks[b].exit.successors())
            if (s != avoid && !seen[s]) {
                seen[s] = true;
                stack.push_back(s);
            }
    }
    return seen;
}

}  // namespace

std::optional<Plan> plan(const ir::Program& p, const std::unordered_set<size_t>& export_blocks, uint16_t alloc_req) {
    std::vector<Site> requests;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            const ir::Inst& inst = p.blocks[b].insts[i];
            if (inst.name == "s_sendmsg" && inst.fields.form == VICIOUS_GFX10_F_SOPP &&
                (inst.fields.imm & 0xF) == alloc_req)
                requests.push_back({b, i});
        }
    if (requests.size() != 1) return std::nullopt;
    const auto [a, ri] = requests[0];
    std::unordered_map<Value, Site> def;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
            for (const auto& w : p.blocks[b].insts[i].writes) def[w.second] = {b, i};
    const auto inst_at = [&](Site s) -> const ir::Inst& { return p.blocks[s.first].insts[s.second]; };
    const auto def_inst = [&](Value v) -> const ir::Inst* {
        const auto it = def.find(v);
        return it == def.end() ? nullptr : &inst_at(it->second);
    };
    const auto scalar_src = [&](const ir::Inst& inst, uint32_t k) -> std::optional<Value> {
        const auto& f = inst.fields;
        if (f.form != VICIOUS_GFX10_F_SOP || k >= f.list_len) return std::nullopt;
        const auto& o = f.list[k];
        if (o.kind != VICIOUS_GFX10_OP_SCALAR || o.b != 1) return std::nullopt;
        const Value v = inst.read(ir::S(o.a));
        if (v == ir::kNone) return std::nullopt;
        return v;
    };
    // a value through its plain copies
    const auto moves = [&](Value v) {
        for (int n = 0; n < 64; ++n) {
            const ir::Inst* inst = def_inst(v);
            if (!inst || inst->name != "s_mov_b32") break;
            const auto w = scalar_src(*inst, 0);
            if (!w) break;
            v = *w;
        }
        return v;
    };
    // m0 = vertices | primitives << 12
    const Value m0 = inst_at({a, ri}).read(ir::S(ir::kM0));
    if (m0 == ir::kNone) return std::nullopt;
    const ir::Inst* orr = def_inst(moves(m0));
    if (!orr || orr->name != "s_or_b32") return std::nullopt;
    const auto s0 = scalar_src(*orr, 0), s1 = scalar_src(*orr, 1);
    if (!s0 || !s1) return std::nullopt;
    const std::array<Value, 2> sides{moves(*s0), moves(*s1)};
    const auto shifted = [&](Value v) -> std::optional<Value> {
        const ir::Inst* inst = def_inst(v);
        if (!inst || inst->fields.form != VICIOUS_GFX10_F_SOP) return std::nullopt;
        const auto& f = inst->fields;
        const bool by_12 = f.list_len > 1 && ((f.list[1].kind == VICIOUS_GFX10_OP_CONST && f.list[1].a == 140) ||
                                              (f.list[1].kind == VICIOUS_GFX10_OP_LITERAL && f.list[1].value == 12));
        if (inst->name != "s_lshl_b32" || !by_12) return std::nullopt;
        const auto w = scalar_src(*inst, 0);
        if (!w) return std::nullopt;
        return moves(*w);
    };
    const auto sh0 = shifted(sides[0]), sh1 = shifted(sides[1]);
    Value vertices, primitives;
    if (!sh0 && sh1) {
        vertices = sides[0];
        primitives = *sh1;
    } else if (sh0 && !sh1) {
        vertices = sides[1];
        primitives = *sh0;
    } else {
        return std::nullopt;
    }
    // V and P: made outside the request block (not by its instructions, not
    // by its joins)
    for (const Value v : {vertices, primitives}) {
        const auto it = def.find(v);
        bool inside = it != def.end() && it->second.first == a;
        for (const auto& phi : p.blocks[a].phis) inside = inside || phi.value == v;
        if (inside) return std::nullopt;
    }
    const auto order = ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(p.blocks.size(), SIZE_MAX);
    for (size_t n = 0; n < order.size(); ++n) index[order[n]] = n;
    const auto idom = ir::idoms(p.blocks, order, index);
    const size_t d = idom[a];
    if (d == SIZE_MAX || d == a) return std::nullopt;  // the request in the entry
    // every block reached from the entry without passing D: no export there
    const std::vector<bool> without_d = reached(p, 0, d);
    bool behind = !export_blocks.contains(d);
    for (const size_t e : export_blocks) behind = behind && !without_d[e];
    if (!behind) return std::nullopt;
    // (nor an end: every lane passes D)
    if (d != 0)
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            const auto k = p.blocks[b].exit.kind;
            if (without_d[b] && (k == ir::ExitKind::End || k == ir::ExitKind::Indirect))
                return std::nullopt;
        }
    // D again from its own successors: a loop, no plan
    std::vector<bool> again(p.blocks.size(), false);
    std::vector<size_t> stack;
    for (const size_t s : p.blocks[d].exit.successors()) stack.push_back(s);
    while (!stack.empty()) {
        const size_t b = stack.back();
        stack.pop_back();
        if (b == d) return std::nullopt;
        if (!again[b]) {
            again[b] = true;
            for (const size_t s : p.blocks[b].exit.successors()) stack.push_back(s);
        }
    }
    return Plan{d, vertices, primitives};
}

}  // namespace vicious::shader::emit::meshexact
