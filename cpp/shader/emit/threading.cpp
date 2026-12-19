// Jump threading for uniform diamonds (threading.h).
#include "shader/emit/threading.h"

#include <optional>
#include <string_view>
#include <unordered_map>

#include "shader/gfx10/isa.h"
#include "shader/resource/resource.h"

namespace vicious::shader::emit::threading {
namespace {

using ir::Value;
using structure::Bool;
using Operand = gfx10::Operand;

bool plain(const gfx10::Fields& v) {
    return v.abs == 0 && v.neg == 0 && v.opsel == 0 && v.clamp == 0 && v.omod == 0 && v.has_sdwa == 0 &&
           v.dpp == VICIOUS_GFX10_DPP_NONE;
}

std::optional<uint32_t> immediate(const Operand& op) {
    if (op.kind == VICIOUS_GFX10_OP_CONST) return resource::inline_constant(op.a);
    if (op.kind == VICIOUS_GFX10_OP_LITERAL) return op.value;
    return std::nullopt;
}

bool is_branch(const structure::LaneExit& e) { return e.kind == ir::ExitKind::Branch; }

}  // namespace

std::vector<std::tuple<size_t, size_t, size_t>> constant_edges(const ir::Program& p, const structure::Structured& st) {
    std::unordered_map<Value, uint32_t> constants;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const auto& block = p.blocks[b];
        for (size_t i = 0; i < block.insts.size(); ++i) {
            const ir::Inst& inst = block.insts[i];
            const auto& f = inst.fields;
            if (inst.name != "v_mov_b32" || st.guards[b][i] != structure::kNoBool || f.form != VICIOUS_GFX10_F_VALU ||
                !plain(f) || f.list_len != 1 || inst.writes.size() != 1)
                continue;
            if (const auto word = immediate(f.list[0])) constants[inst.writes[0].second] = *word;
        }
    }
    std::vector<std::tuple<size_t, size_t, size_t>> edges;
    for (size_t join = 0; join < p.blocks.size(); ++join) {
        const ir::Block& block = p.blocks[join];
        const structure::LaneExit& ex = st.exits[join];
        if (!is_branch(ex)) continue;
        const Bool when = ex.when;
        if (when == structure::kTrue || when == structure::kFalse) continue;
        // Keep memory accesses and wave operations at their original
        // reconvergence point. Only duplicate scalar ALU and comparisons.
        bool simple = true;
        for (const auto& i : block.insts) {
            switch (i.fields.form) {
                case VICIOUS_GFX10_F_SOP:
                    break;
                case VICIOUS_GFX10_F_SOPP:
                    simple = simple && i.name.starts_with("s_cbranch_");
                    break;
                case VICIOUS_GFX10_F_VALU:
                    simple = simple && i.name.starts_with("v_cmp_");
                    break;
                default:
                    simple = false;
            }
        }
        if (!simple || block.preds.size() != 2) continue;
        const size_t a = block.preds[0], b = block.preds[1];
        // A triangle has a direct edge from the fork to the join. A full
        // diamond has an unconditional jump at the end of each arm.
        const auto arm_from = [&](size_t arm) -> std::optional<size_t> {
            const auto& preds = p.blocks[arm].preds;
            if (preds.size() == 1 && p.blocks[arm].exit == ir::Exit::jump(join)) return preds[0];
            return std::nullopt;
        };
        const auto fa = arm_from(a), fb = arm_from(b);
        size_t fork;
        if (fa && fb && *fa == *fb)
            fork = *fa;
        else if (fb && *fb == a)
            fork = *fb;
        else if (fa && *fa == b)
            fork = *fa;
        else
            continue;
        if (fork == join || a == b) continue;
        if (!is_branch(st.exits[fork])) continue;
        const Bool entry = st.exits[fork].when;
        bool uniform = true;
        for (const auto& atom : st.bools.support(entry)) uniform = uniform && atom.kind == structure::AtomKind::Uniform;
        if (!uniform) continue;
        for (size_t edge = 0; edge < block.preds.size(); ++edge) {
            const size_t pred = block.preds[edge];
            const auto value = [&](Value v) -> std::optional<uint32_t> {
                Value input = v;
                for (const auto& phi : block.phis)
                    if (phi.value == v) {
                        input = phi.args[edge];
                        break;
                    }
                const auto it = constants.find(input);
                if (it == constants.end()) return std::nullopt;
                return it->second;
            };
            // Restrict the branch's decision diagram to known comparisons.
            // Unknown tests stop the proof. Keep the original join for the
            // other arm, which may still go either way.
            Bool cond = when;
            structure::Atom atom;
            Bool lo = 0, hi = 0;
            while (st.bools.node(cond, atom, lo, hi) && atom.kind == structure::AtomKind::Lane) {
                const Value id = atom.a;
                const ir::Inst* inst = nullptr;
                for (const auto& i : block.insts) {
                    for (const auto& w : i.writes)
                        if (w.second == id) {
                            inst = &i;
                            break;
                        }
                    if (inst) break;
                }
                if (!inst) break;
                const auto& f = inst->fields;
                if (f.form != VICIOUS_GFX10_F_VALU || f.list_len != 2) break;
                const auto operand = [&](const Operand& op) -> std::optional<uint32_t> {
                    if (op.kind == VICIOUS_GFX10_OP_VECTOR) {
                        if (op.b != 1) return std::nullopt;
                        const Value r = inst->read(ir::V(op.a));
                        if (r == ir::kNone) return std::nullopt;
                        return value(r);
                    }
                    return immediate(op);
                };
                const auto x = operand(f.list[0]), y = operand(f.list[1]);
                if (!x || !y || !plain(f)) break;
                const std::string_view name = inst->name;
                bool yes;
                if (name == "v_cmp_eq_u32" || name == "v_cmp_eq_i32")
                    yes = *x == *y;
                else if (name == "v_cmp_ne_u32" || name == "v_cmp_ne_i32")
                    yes = *x != *y;
                else
                    break;
                cond = yes ? hi : lo;
            }
            if (cond == structure::kTrue || cond == structure::kFalse) {
                edges.emplace_back(pred, join, cond == structure::kTrue ? ex.taken : ex.not_taken);
                break;
            }
        }
    }
    return edges;
}

}  // namespace vicious::shader::emit::threading
