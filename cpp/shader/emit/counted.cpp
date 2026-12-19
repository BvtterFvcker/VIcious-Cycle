// Loops that count to a literal (counted.h).
#include "shader/emit/counted.h"

#include <string_view>

#include "shader/gfx10/isa.h"
#include "shader/resource/resource.h"

namespace vicious::shader::emit::counted {
namespace {

using ir::Value;
using Operand = gfx10::Operand;

// The most passes a count is followed for. A loop that counts further is not
// told from one that does not end, and keeps the limit.
constexpr uint32_t FOLLOWED = 1u << 20;

enum class Rel : uint8_t { Eq, Ne, Gt, Ge, Lt, Le };

bool holds(Rel rel, bool is_signed, uint32_t a, uint32_t b) {
    const int order = is_signed ? (int32_t(a) < int32_t(b) ? -1 : int32_t(a) > int32_t(b) ? 1 : 0)
                                : (a < b ? -1 : a > b ? 1 : 0);
    switch (rel) {
        case Rel::Eq:
            return order == 0;
        case Rel::Ne:
            return order != 0;
        case Rel::Gt:
            return order > 0;
        case Rel::Ge:
            return order >= 0;
        case Rel::Lt:
            return order < 0;
        case Rel::Le:
            return order <= 0;
    }
    return false;
}

// (the integers 0 to 64 and -1 to -16; not the floats and the flags)
std::optional<uint32_t> immediate(const Operand& op) {
    if (op.kind == VICIOUS_GFX10_OP_CONST && op.a >= 128 && op.a <= 208) return resource::inline_constant(op.a);
    if (op.kind == VICIOUS_GFX10_OP_LITERAL) return op.value;
    return std::nullopt;
}

bool scalar1(const Operand& op) { return op.kind == VICIOUS_GFX10_OP_SCALAR && op.b == 1; }

uint32_t sext16(uint16_t k) { return uint32_t(int32_t(int16_t(k))); }

// The one value an instruction reads, from a scalar register.
std::optional<Value> one_scalar_read(const ir::Inst& inst) {
    if (inst.reads.size() != 1 || !ir::is_s(inst.reads[0].first)) return std::nullopt;
    return inst.reads[0].second;
}

struct Compare {
    Rel rel;
    bool is_signed;
    uint32_t k;
    Value tested;
};

// A 32-bit scalar compare of a register with a constant.
std::optional<Compare> compare(const ir::Inst& inst) {
    std::string_view rest = inst.name;
    bool immediate_form;
    if (rest.starts_with("s_cmpk_")) {
        immediate_form = true;
        rest.remove_prefix(7);
    } else if (rest.starts_with("s_cmp_")) {
        immediate_form = false;
        rest.remove_prefix(6);
    } else {
        return std::nullopt;
    }
    const size_t cut = rest.find('_');
    if (cut == std::string_view::npos) return std::nullopt;
    const std::string_view rel_name = rest.substr(0, cut), ty = rest.substr(cut + 1);
    bool is_signed;
    if (ty == "i32")
        is_signed = true;
    else if (ty == "u32")
        is_signed = false;
    else
        return std::nullopt;
    Rel rel;
    if (rel_name == "eq")
        rel = Rel::Eq;
    else if (rel_name == "lg")
        rel = Rel::Ne;
    else if (rel_name == "gt")
        rel = Rel::Gt;
    else if (rel_name == "ge")
        rel = Rel::Ge;
    else if (rel_name == "lt")
        rel = Rel::Lt;
    else if (rel_name == "le")
        rel = Rel::Le;
    else
        return std::nullopt;
    const auto& f = inst.fields;
    if (f.form != VICIOUS_GFX10_F_SOP) return std::nullopt;
    uint32_t k;
    if (immediate_form && f.list_len == 1 && scalar1(f.list[0]) && f.has_imm) {
        k = is_signed ? sext16(f.imm) : uint32_t(f.imm);
    } else if (!immediate_form && f.list_len == 2 && scalar1(f.list[0])) {
        const auto c = immediate(f.list[1]);
        if (!c) return std::nullopt;
        k = *c;
    } else {
        return std::nullopt;
    }
    const auto v = one_scalar_read(inst);
    if (!v) return std::nullopt;
    return Compare{rel, is_signed, k, *v};
}

// A register stepped by a constant: the value stepped and the step.
std::optional<std::pair<Value, uint32_t>> stepped(const ir::Inst& inst) {
    const auto& f = inst.fields;
    if (f.form != VICIOUS_GFX10_F_SOP) return std::nullopt;
    const auto from = one_scalar_read(inst);
    if (!from) return std::nullopt;
    const std::string_view name = inst.name;
    uint32_t step;
    if ((name == "s_add_i32" || name == "s_add_u32") && f.list_len == 2 &&
        (scalar1(f.list[0]) || scalar1(f.list[1]))) {
        const auto c = immediate(scalar1(f.list[0]) ? f.list[1] : f.list[0]);
        if (!c) return std::nullopt;
        step = *c;
    } else if ((name == "s_sub_i32" || name == "s_sub_u32") && f.list_len == 2 && scalar1(f.list[0])) {
        const auto c = immediate(f.list[1]);
        if (!c) return std::nullopt;
        step = 0u - *c;
    } else if (name == "s_addk_i32" && f.list_len == 0 && f.has_imm) {
        step = sext16(f.imm);
    } else {
        return std::nullopt;
    }
    if (step == 0) return std::nullopt;
    return std::pair{*from, step};
}

}  // namespace

Counted::Counted(const ir::Program& p) : p_(&p) {
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
            for (const auto& w : p.blocks[b].insts[i].writes) made_[w.second] = {b, i};
}

const ir::Inst* Counted::inst(Value v) const {
    const auto it = made_.find(v);
    if (it == made_.end()) return nullptr;
    return &p_->blocks[it->second.first].insts[it->second.second];
}

// `v`, or the value it is a plain copy of (s_mov_b32 of a register).
Value Counted::source(Value v) const {
    for (int n = 0; n < 8; ++n) {
        const ir::Inst* in = inst(v);
        if (!in || in->fields.form != VICIOUS_GFX10_F_SOP) break;
        const auto& f = in->fields;
        if (in->name != "s_mov_b32" || f.list_len != 1 || !scalar1(f.list[0])) break;
        const auto from = one_scalar_read(*in);
        if (!from) break;
        v = *from;
    }
    return v;
}

// `v` as a value plus a constant: the value under its constant steps and
// plain copies.
std::pair<Value, uint32_t> Counted::plus(Value v) const {
    v = source(v);
    uint32_t by = 0;
    for (int n = 0; n < 64; ++n) {
        const ir::Inst* in = inst(v);
        if (!in) break;
        const auto s = stepped(*in);
        if (!s) break;
        by += s->second;
        v = source(s->first);
    }
    return {v, by};
}

// The constant `v` is, where one instruction says so.
std::optional<uint32_t> Counted::constant(Value v) const {
    const ir::Inst* in = inst(source(v));
    if (!in) return std::nullopt;
    const auto& f = in->fields;
    if (f.form != VICIOUS_GFX10_F_SOP) return std::nullopt;
    if (in->name == "s_mov_b32" && f.list_len == 1) return immediate(f.list[0]);
    if (in->name == "s_movk_i32" && f.list_len == 0 && f.has_imm) return sext16(f.imm);
    return std::nullopt;
}

std::optional<uint32_t> Counted::passes(size_t header, const std::function<bool(size_t)>& back) const {
    const ir::Block& h = p_->blocks[header];
    size_t at = 0, latch = 0, latches = 0;
    for (size_t n = 0; n < h.preds.size(); ++n)
        if (back(h.preds[n])) {
            if (latches++ == 0) at = n, latch = h.preds[n];
        }
    if (latches != 1) return std::nullopt;
    const ir::Block& l = p_->blocks[latch];
    if (l.exit.kind != ir::ExitKind::Branch) return std::nullopt;
    const size_t taken = l.exit.a, not_taken = l.exit.b;
    if ((taken == header) == (not_taken == header)) return std::nullopt;
    if (l.insts.empty()) return std::nullopt;
    const ir::Inst& branch = l.insts.back();
    bool on;
    if (branch.name == "s_cbranch_scc1")
        on = true;
    else if (branch.name == "s_cbranch_scc0")
        on = false;
    else
        return std::nullopt;
    // The back edge is taken while the compare gives this.
    const bool stays = on == (taken == header);
    const Value scc = branch.read(ir::kScc);
    if (scc == ir::kNone) return std::nullopt;
    const ir::Inst* test = inst(scc);
    if (!test) return std::nullopt;
    const auto cmp = compare(*test);
    if (!cmp) return std::nullopt;
    // The join the test reads, and what the back edge gives it.
    const auto [join_value, ahead] = plus(cmp->tested);
    const ir::Phi* join = nullptr;
    for (const auto& phi : h.phis)
        if (phi.value == join_value) {
            join = &phi;
            break;
        }
    if (!join || join->args.size() != h.preds.size()) return std::nullopt;
    std::optional<uint32_t> start;
    uint32_t step = 0;
    for (size_t i = 0; i < join->args.size(); ++i) {
        if (i == at) {
            const auto [from, by] = plus(join->args[i]);
            if (from != join->value || by == 0) return std::nullopt;
            step = by;
        } else {
            const auto c = constant(join->args[i]);
            if (!c) return std::nullopt;
            if (start && *start != *c) return std::nullopt;
            start = c;
        }
    }
    if (!start) return std::nullopt;
    uint32_t c = *start;
    for (uint32_t n = 1; n <= FOLLOWED; ++n) {
        if (holds(cmp->rel, cmp->is_signed, c + ahead, cmp->k) != stays) return n;
        c += step;
    }
    return std::nullopt;
}

}  // namespace vicious::shader::emit::counted
