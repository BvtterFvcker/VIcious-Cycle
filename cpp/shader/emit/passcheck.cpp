// Diagnostics: the finished program looked at after every clean-up pass.
//
// VICIOUS_PASS_CHECK=1: after each pass every value stands before each reached
//   read of it, each phi names exactly the reached blocks before it, and the
//   types of operands, results and branch conditions fit. The first fault of a
//   program is said with the pass, the block and the instruction.
// VICIOUS_PASS_STOP=<n>: passes after the n-th of a program are left out: with
//   the last n that still draws right, the next pass is the one at fault.
// VICIOUS_PASS_LOG=<first digits of a program's hash>, or 1 for all: what each
//   pass changed.
// Other programs come out of a run with VICIOUS_PASS_STOP: a cache folder of its own.
#include "shader/emit/module.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <cstdlib>
#include <format>
#include <string>

#include "core/log.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/env.h"

namespace vicious::shader::emit {

namespace {

constexpr int32_t ERROR_ = 1, WARN = 2, INFO = 3;
void say(int32_t level, const std::string& text) { core::log_line(core::Area::Full, level, "vicious_gpu::shader_passes", text); }

struct Asked {
    bool check = false, any = false;
    uint32_t stop = UINT32_MAX;
    std::string log;
};
const Asked& asked() {
    static const Asked a = [] {
        Asked x;
        x.check = switch_text(env_var("VICIOUS_PASS_CHECK").value_or("")) == "1";
        x.log = switch_text(env_var("VICIOUS_PASS_LOG").value_or(""));
        if (const auto n = env_var("VICIOUS_PASS_STOP"); n && !n->empty()) x.stop = uint32_t(std::strtoul(n->c_str(), nullptr, 10));
        x.any = x.check || !x.log.empty() || x.stop != UINT32_MAX;
        return x;
    }();
    return a;
}

}  // namespace

std::string Module::fault() const {
    const Analysis a = analyze();
    struct Place {
        size_t block = SIZE_MAX, at = 0;
    };
    std::vector<Place> place(insts_.size());
    for (size_t b : a.rpo) {
        size_t k = 0;
        for (const auto* list : {&blocks_[b].phis, &blocks_[b].body})
            for (uint32_t i : *list) {
                if (place[i].block != SIZE_MAX) return std::format("block {}: instruction {} stands twice", b, i);
                place[i] = {b, k++};
            }
    }
    const auto at_end = [&](V v, size_t b) { return v.kind != V::Inst || (place[v.i].block != SIZE_MAX && a.dominates(place[v.i].block, b)); };
    const auto one_bit = [&](Ty t) { return types_[t.id].kind == TypeDef::Int && types_[t.id].n == 1; };
    const auto pointee = [&](V v) -> std::optional<Ty> {
        const TypeDef& t = types_[type_of(v).id];
        return t.kind == TypeDef::Ptr ? std::optional(t.of) : std::nullopt;
    };
    for (size_t b : a.rpo) {
        const Block& blk = blocks_[b];
        size_t k = 0;
        for (const auto* list : {&blk.phis, &blk.body})
            for (uint32_t i : *list) {
                const size_t at = k++;
                const Inst& inst = insts_[i];
                const Op& op = inst.op;
                const auto bad = [&](std::string_view what) { return std::format("block {}: instruction {}: {}", b, i, what); };
                if ((op.kind == Op::Phi) != (list == &blk.phis)) return bad("a phi among the others, or another among the phis");
                if (op.kind == Op::Phi) {
                    std::vector<size_t> from, want = a.preds[b];
                    // (code nobody reaches is left out when the program is written)
                    for (const auto& x : op.incoming)
                        if (x.second < a.preds.size() && (x.second == 0 || a.idom[x.second] != SIZE_MAX)) from.push_back(x.second);
                    std::sort(from.begin(), from.end());
                    std::sort(want.begin(), want.end());
                    want.erase(std::unique(want.begin(), want.end()), want.end());
                    if (from != want) return bad("the phi's blocks are not those before it");
                    for (const auto& [v, q] : op.incoming) {
                        if (std::find(want.begin(), want.end(), q) == want.end()) continue;
                        if (!at_end(v, q)) return bad(std::format("the phi's value from block {} does not stand there", q));
                        if (type_of(v) != inst.ty) return bad(std::format("the phi's value from block {} is of another type", q));
                    }
                    continue;
                }
                bool there = true;
                for_each_operand(op, [&](V v) {
                    if (v.kind != V::Inst) return;
                    const Place& p = place[v.i];
                    there = there && p.block != SIZE_MAX && (p.block == b ? p.at < at : a.dominates(p.block, b));
                });
                if (!there) return bad("reads a value that does not stand before it");
                const auto same = [&](V x, V y) { return type_of(x) == type_of(y); };
                switch (op.kind) {
                case Op::Bin:
                    if (!same(op.a, op.b) || type_of(op.a) != inst.ty) return bad("operands of a sum are of other types");
                    break;
                case Op::Cmp:
                    if (!same(op.a, op.b) || !one_bit(inst.ty)) return bad("a compare of two types, or not of one bit");
                    break;
                case Op::Select:
                    if (!one_bit(type_of(op.a)) || !same(op.b, op.c) || type_of(op.b) != inst.ty) return bad("a choice between two types, or not by one bit");
                    break;
                case Op::Extract: {
                    const TypeDef& t = types_[type_of(op.a).id];
                    if (t.kind != TypeDef::Struct || op.n >= t.fields.size() || t.fields[op.n] != inst.ty) return bad("takes a part that is not there");
                    break;
                }
                case Op::Load:
                    if (pointee(op.a) != std::optional(inst.ty)) return bad("reads through a pointer to another type");
                    break;
                case Op::Store:
                    if (pointee(op.a) != std::optional(type_of(op.b))) return bad("writes through a pointer to another type");
                    break;
                case Op::AtomicRmw:
                    if (pointee(op.a) != std::optional(type_of(op.b)) || type_of(op.b) != inst.ty) return bad("an atomic of another type");
                    break;
                case Op::Call: {
                    if (op.n >= funcs_.size()) return bad("calls what is not there");
                    const TypeDef& f = types_[funcs_[op.n].ty.id];
                    bool fits = f.kind == TypeDef::Func && f.fields.size() == op.args.size() && f.of == inst.ty;
                    for (size_t n = 0; fits && n < op.args.size(); ++n) fits = f.fields[n] == type_of(op.args[n]);
                    if (!fits) return bad("calls " + funcs_[op.n].name + " with other types");
                    break;
                }
                default: break;
                }
            }
        if (!blk.term) return std::format("block {}: has no end", b);
        if (blk.term->kind == Term::CondBr && (!at_end(blk.term->cond, b) || !one_bit(type_of(blk.term->cond))))
            return std::format("block {}: its branch's condition does not stand there, or is not of one bit", b);
    }
    return {};
}

void Module::passes_begin() {
    if (!asked().any) return;
    pass_ = 0;
    broken_ = false;
    if (!asked().check) return;
    if (const std::string f = fault(); !f.empty()) {
        broken_ = true;
        say(WARN, std::format("program {:016x} is not sound before its first pass: {}", by_hash::current_hash(), f));
    }
}

bool Module::pass_allowed() { return !asked().any || ++pass_ <= asked().stop; }

void Module::passed(const char* name, bool changed) {
    if (!asked().any) return;
    if (!asked().log.empty() && (asked().log == "1" || std::format("{:016x}", by_hash::current_hash()).starts_with(asked().log))) {
        size_t blocks = 0, code = 0;
        for (size_t b : in_order()) ++blocks, code += blocks_[b].phis.size() + blocks_[b].body.size();
        say(INFO, std::format("program {:016x}, pass {} ({}): {}; {} instructions in {} blocks", by_hash::current_hash(), pass_, name,
                              changed ? "changed it" : "changed nothing", code, blocks));
    }
    if (!asked().check || broken_) return;
    if (const std::string f = fault(); !f.empty()) {
        broken_ = true;
        say(ERROR_, std::format("program {:016x} is broken by pass {} ({}): {}", by_hash::current_hash(), pass_, name, f));
    }
}

}  // namespace vicious::shader::emit

#endif  // VICIOUS_DIAGNOSTICS
