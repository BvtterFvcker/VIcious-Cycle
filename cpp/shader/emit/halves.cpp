// Typed buffer accesses that move 16-bit halves.
//
// On the console a typed buffer access converts by its view's format, and
// _d16 only packs two 16-bit results a register: through a 16-bit integer
// view each channel's 16 bits move as they are, and the code reads them as
// halves. A format load of whole dwords whose result the code reads only as
// one half float likewise reads a 16-bit integer view: through a float view
// it would get a converted float, which the code does not take apart. Such
// accesses are lowered as unsigned integer accesses through an unsigned
// handle, and the place their descriptor is loaded from is named for the
// host (the translation's half views), which shows a 16-bit float or signed
// view there as its unsigned twin.
#include <algorithm>
#include <unordered_set>
#include <vector>

#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using resource::Role;
using resource::RootType;
using resource::Source;
using SK = resource::SourceKind;

namespace {

bool in(const std::vector<Reg>& regs, Reg r) { return std::find(regs.begin(), regs.end(), r) != regs.end(); }

// Whether every use of `value`, a typed buffer load's result, reads one
// 16-bit half of it as a half float: a v_cvt_f32_f16 source, or a
// v_fma_mix* source whose op_sel_hi bit is set. A use is a read as an
// operand (a later write of the register under EXEC reads the old value
// only to keep it in the lanes it leaves alone); a phi carries the value
// on, and its own uses count. False without a use.
bool read_only_as_halves(const Program& p, const Readers& readers, Value start) {
    bool used = false;
    std::unordered_set<Value> seen{start};
    std::vector<Value> todo{start};
    while (!todo.empty()) {
        const Value value = todo.back();
        todo.pop_back();
        if (const auto joins = readers.phis.find(value); joins != readers.phis.end())
            for (const Value v : joins->second)
                if (seen.insert(v).second) todo.push_back(v);
        if (const auto at = readers.insts.find(value); at != readers.insts.end()) {
            for (const Site& site : at->second) {
                const ir::Inst& i = p.blocks[site.first].insts[site.second];
                const auto operands = ir::operand_reads(i, p.wave64, p.vgprs);
                std::vector<Reg> regs;
                for (const auto& r : i.reads)
                    if (r.second == value && in(operands, r.first)) regs.push_back(r.first);
                if (regs.empty()) continue;
                used = true;
                const auto& v = i.fields;
                if (v.form != VICIOUS_GFX10_F_VALU) return false;
                if (i.name == "v_cvt_f32_f16") {
                } else if (i.name == "v_fma_mix_f32" || i.name == "v_fma_mixlo_f16" || i.name == "v_fma_mixhi_f16") {
                    bool whole = false;
                    for (uint32_t k = 0; k < v.list_len && !whole; ++k) {
                        const auto& op = v.list[k];
                        whole = op.kind == VICIOUS_GFX10_OP_VECTOR && in(regs, ir::V(op.a)) &&
                                ((v.opsel_hi >> k) & 1) == 0;
                    }
                    if (whole) return false;
                } else {
                    return false;
                }
            }
        }
    }
    return used;
}

// Whether `inst` is a format load of whole dwords (not d16) whose every
// channel is read only as halves. Not a tbuffer load: its format is the
// instruction's, not the view's, and it is lowered as a raw read with that
// format's conversion.
bool format_load_read_as_halves(const Program& p, const Readers& readers, const ir::Inst& inst) {
    const auto& f = inst.fields;
    if (f.form != VICIOUS_GFX10_F_BUFFER || f.data.kind != VICIOUS_GFX10_OP_VECTOR) return false;
    const uint8_t reg = f.data.a;
    constexpr std::string_view prefix = "buffer_load_format_";
    if (!inst.name.starts_with(prefix)) return false;
    const std::string_view rest = inst.name.substr(prefix.size());
    uint8_t count = 0;
    if (rest == "x") count = 1;
    else if (rest == "xy") count = 2;
    else if (rest == "xyz") count = 3;
    else if (rest == "xyzw") count = 4;
    else return false;
    for (uint8_t k = 0; k < count; ++k) {
        const Value v = inst.write(ir::V(uint8_t(reg + k)));
        if (v == ir::kNone || !read_only_as_halves(p, readers, v)) return false;
    }
    return true;
}

// Whether `inst` moves 16-bit halves through its view: a d16 typed buffer
// access, or a format load read only as halves.
bool moves_halves(const Program& p, const Readers& readers, const ir::Inst& inst) {
    return (inst.name.starts_with("buffer_") && inst.name.find("_format_d16_") != std::string_view::npos) ||
           format_load_read_as_halves(p, readers, inst);
}

}  // namespace

// The table descriptor `src` is, as (root parameter, dword in the table),
// when the code loads it from a fixed place in a table: the load's own place
// (the traced offset plus the first dword read), not the start of the range
// its used-resource entry describes. nullopt for a descriptor picked at run
// time, built in the code, or chosen by control flow.
std::optional<std::pair<uint8_t, uint32_t>> Lower::table_place(const Source& src) const {
    if (src.kind != SK::Loaded) return std::nullopt;
    const auto a = scalar.find(src.load);
    if (a == scalar.end()) return std::nullopt;
    const auto& layout = x.native.layout;
    if (a->second.param >= layout.size()) return std::nullopt;
    const auto& rp = layout[a->second.param];
    if (rp.root != RootType::Table || a->second.dynamic != ir::kNone) return std::nullopt;
    return std::pair<uint8_t, uint32_t>{rp.slot, a->second.offset / 4 + uint32_t(src.first)};
}

// The table places every access through which moves halves. A place the
// program reaches otherwise too is left out (a format load of numbers beside
// one of halves, a raw or scalar load, a descriptor chosen by control flow),
// and so is every place of a table the program also picks from at run time:
// what the program makes of such a view is not halves alone.
std::set<std::pair<uint8_t, uint32_t>> Lower::places_read_as_halves() const {
    std::set<std::pair<uint8_t, uint32_t>> found, other;
    std::unordered_set<uint8_t> picked;
    for (const auto& d : x.res.descriptors) {
        if (d.role == Role::Sampler) continue;
        const ir::Inst* inst = nullptr;
        if (d.site.first < x.p.blocks.size() && d.site.second < x.p.blocks[d.site.first].insts.size())
            inst = &x.p.blocks[d.site.first].insts[d.site.second];
        const bool half = d.source.kind == SK::Loaded && inst && moves_halves(x.p, readers, *inst);
        for (const Source* leaf : leaves(d.source)) {
            if (leaf->kind != SK::Loaded) continue;
            const auto a = scalar.find(leaf->load);
            if (a == scalar.end()) continue;
            if (a->second.dynamic != ir::kNone) {
                const auto& layout = x.native.layout;
                if (a->second.param < layout.size() && layout[a->second.param].root == RootType::Table)
                    picked.insert(layout[a->second.param].slot);
            } else if (const auto place = table_place(*leaf)) {
                if (half) found.insert(*place);
                else other.insert(*place);
            }
        }
    }
    std::erase_if(found, [&](const auto& p) { return other.count(p) || picked.count(p.first); });
    return found;
}

// The place `src`, read by `inst`, moves halves through, if it is one of the
// places read as halves and `inst` moves halves.
std::optional<std::pair<uint8_t, uint32_t>> Lower::half_place(const Source& src, const ir::Inst& inst) const {
    const auto p = table_place(src);
    if (p && halves_only.count(*p) && moves_halves(x.p, readers, inst)) return p;
    return std::nullopt;
}

}  // namespace vicious::shader::emit
