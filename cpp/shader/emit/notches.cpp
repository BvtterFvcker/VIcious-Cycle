// (Old cave marks which skin a thing wears, 0 to 31, as notch on a stick of 65535 notches: puts it there as one part of so
// many, and later counts it back, whole ones only. Nobody here has such a stick; ours has 256 times as many notches less
// a few, and no notch of ours stands where one of theirs did. Each comes back a hair short, whole ones only are counted,
// and thing wears skin of the one before: every one but 0. A 64th of a notch more before counting, and all 65535 come
// back right; it is more than hair, knife and eye take together and far too little for next notch.)
#include <bit>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;

namespace {

// Taken as it lies: not turned, cut, grown, halved, nor from a neighbour's paw.
bool as_it_lies(const ir::Inst& in) {
    const auto& f = in.fields;
    return f.form == VICIOUS_GFX10_F_VALU && !f.neg && !f.abs && !f.neg_hi && !f.opsel && !f.omod && !f.clamp &&
           !f.has_sdwa && f.dpp == VICIOUS_GFX10_DPP_NONE;
}

}  // namespace

// Who cut what `in` picks up as `o`.
const ir::Inst* Lower::cutter(const ir::Inst& in, const Operand& o) const {
    if (!is_vector(o)) return nullptr;
    const auto v = read_of(in, ir::V(o.a));
    const auto d = v ? def_block.find(*v) : def_block.end();
    if (d == def_block.end()) return nullptr;
    for (const auto& by : x.p.blocks[d->second].insts)
        for (const auto& w : by.writes)
            if (w.second == *v) return &by;
    return nullptr;
}

// Whole ones counted of (one look at stick) times 65535.
bool Lower::counts_notches(const ir::Inst& in) const {
    static const bool on = switch_set("VICIOUS_STEP_J7");
    if (!on) return false;
    if (!as_it_lies(in) || in.fields.list_len < 1) return false;
    const ir::Inst* times = cutter(in, in.fields.list[0]);
    if (!times || (times->name != "v_mul_f32" && times->name != "v_mul_legacy_f32")) return false;
    const auto& f = times->fields;
    if (!as_it_lies(*times) || f.list_len != 2) return false;
    const auto all = [](const Operand& o) {
        return o.kind == VICIOUS_GFX10_OP_LITERAL && o.value == std::bit_cast<uint32_t>(65535.0f);
    };
    if (all(f.list[0]) == all(f.list[1])) return false;
    const ir::Inst* look = cutter(*times, f.list[all(f.list[0]) ? 1 : 0]);
    return look && (look->name == "image_load" || look->name == "image_load_mip") && look->fields.dmask == 1 &&
           !look->fields.d16 && !look->fields.tfe;
}

}  // namespace vicious::shader::emit
