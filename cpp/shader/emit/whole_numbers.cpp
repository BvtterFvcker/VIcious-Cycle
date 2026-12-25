// Which values of a program are whole numbers or bit masks (whole_numbers.h).
#include "shader/emit/whole_numbers.h"

#include <algorithm>
#include <string_view>
#include <unordered_set>

#include "shader/emit/lower.h"

namespace vicious::shader::emit {
namespace {

bool one_of(std::string_view name, std::initializer_list<std::string_view> all) {
    return std::find(all.begin(), all.end(), name) != all.end();
}

bool begins(std::string_view name, std::initializer_list<std::string_view> all) {
    return std::any_of(all.begin(), all.end(), [&](std::string_view p) { return ir::starts(name, p); });
}

// Its result is whatever its sources are: copies, choices, and the bit by bit
// operations a compiler also uses on floats (a sign cleared, set or copied).
// `sources` of its operands are values; the rest are a condition or a lane.
bool passes(std::string_view name, size_t& sources) {
    sources = SIZE_MAX;
    if (one_of(name, {"v_cndmask_b32", "s_cselect_b32"})) {
        sources = 2;
        return true;
    }
    if (one_of(name, {"v_readlane_b32", "v_writelane_b32", "v_permlane16_b32", "v_permlanex16_b32"})) {
        sources = 1;
        return true;
    }
    return one_of(name, {"v_mov_b32", "v_readfirstlane_b32", "s_mov_b32", "s_cmov_b32", "v_not_b32", "s_not_b32",
                         "v_and_b32", "v_or_b32", "v_xor_b32", "v_xnor_b32", "v_bfi_b32", "v_and_or_b32", "v_or3_b32",
                         "v_xor3_b32", "s_and_b32", "s_or_b32", "s_xor_b32", "s_andn2_b32", "s_orn2_b32",
                         "s_nand_b32", "s_nor_b32", "s_xnor_b32"});
}

// Its result is a whole number whatever its sources are.
bool counts(std::string_view name) {
    if (begins(name, {"v_lshl", "v_lshr", "v_ashr", "v_bfe_", "v_bfm_", "v_bfrev", "v_bcnt", "v_ffb", "v_mbcnt", "v_mul_lo_",
                      "v_mul_hi_", "v_mul_u32_u24", "v_mul_i32_i24", "v_cvt_u32_", "v_cvt_i32_", "v_cvt_flr_i32",
                      "v_cvt_rpi_i32", "s_lshl", "s_lshr", "s_ashr", "s_bfe_", "s_bfm_", "s_brev", "s_bcnt", "s_ff",
                      "s_flbit", "s_mul_"}))
        return true;
    if (!begins(name, {"v_add", "v_sub", "v_mad_", "v_min", "v_max", "v_med3_", "v_xad_", "s_add", "s_sub", "s_min", "s_max",
                       "s_abs"}))
        return false;
    return ir::has(name, "_u32") || ir::has(name, "_i32");
}

// The bytes from one of a paired access's places to the next.
uint32_t stride(std::string_view name) {
    const uint32_t unit = ir::has(name, "_b64") ? 8 : 4;
    return ir::has(name, "st64") ? unit * 64 : unit;
}

}  // namespace

void WholeNumbers::index() {
    indexed = true;
    for (const auto& [reg, v] : p.inputs)
        if (ir::is_v(reg)) starts.insert(v);
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const ir::Block& block = p.blocks[b];
        for (size_t k = 0; k < block.phis.size(); ++k) defs[block.phis[k].value] = Def{b, k, true};
        for (size_t i = 0; i < block.insts.size(); ++i) {
            const ir::Inst& in = block.insts[i];
            for (const auto& [reg, v] : in.writes) defs[v] = Def{b, i, false};
            if (in.fields.form != VICIOUS_GFX10_F_DS || in.fields.gds) continue;
            const auto& f = in.fields;
            const uint32_t at = uint32_t(f.offset0) | uint32_t(f.offset1) << 8;
            const auto data = [&](size_t k, uint8_t dword) {
                return k < f.list_len && is_vector(f.list[k]) ? in.read(ir::V(f.list[k].a + dword)) : ir::kNone;
            };
            if (ir::starts(in.name, "ds_read")) continue;
            if (ir::starts(in.name, "ds_write2")) {
                const uint32_t each = stride(in.name);
                const uint8_t dwords = ir::has(in.name, "_b64") ? 2 : 1;
                for (uint8_t d = 0; d < dwords; ++d) {
                    shared[f.offset0 * each + d * 4].stored.push_back(data(0, d));
                    shared[f.offset1 * each + d * 4].stored.push_back(data(1, d));
                }
            } else if (one_of(in.name, {"ds_write_b32", "ds_write_b64", "ds_write_b96", "ds_write_b128"})) {
                const uint8_t dwords = !f.list_len ? 0 : f.list[0].b;
                for (uint8_t d = 0; d < dwords; ++d) shared[at + d * 4].stored.push_back(data(0, d));
            } else if (ir::starts(in.name, "ds_write") || ir::has(in.name, "_f32") || ir::has(in.name, "_f64")) {
                shared[at].other = true;
            } else if (one_of(in.name, {"ds_wrxchg_rtn_b32", "ds_cmpst_b32", "ds_cmpst_rtn_b32"})) {
                shared[at].other = true;
            } else if (ir::has(in.name, "32")) {
                shared[at].whole = true;
            }
        }
    }
}

// Whether operand `o` of `in` was made as a run of ones or a bit at a counted
// place, or chosen from one.
bool WholeNumbers::run_of_ones(const ir::Inst& in, const gfx10::Operand& o, int depth) const {
    const ir::Value v = is_vector(o) ? in.read(ir::V(o.a)) : is_scalar(o) && o.a != NULL_ ? in.read(ir::S(o.a)) : ir::kNone;
    const auto it = v == ir::kNone ? defs.end() : defs.find(v);
    if (it == defs.end() || it->second.phi || depth == 0) return false;
    const ir::Inst& by = p.blocks[it->second.block].insts[it->second.inst];
    if (begins(by.name, {"v_bfm_b32", "s_bfm_b32", "v_lshl", "s_lshl"})) return true;
    if (!one_of(by.name, {"v_cndmask_b32", "s_cselect_b32", "v_mov_b32", "s_mov_b32", "v_not_b32", "s_not_b32"})) return false;
    for (size_t k = 0; k < std::min<size_t>(by.fields.list_len, 2); ++k)
        if (run_of_ones(by, by.fields.list[k], depth - 1)) return true;
    return false;
}

bool WholeNumbers::holds(ir::Value v) {
    if (const auto it = known.find(v); it != known.end()) return it->second;
    if (!indexed) index();
    std::unordered_set<ir::Value> seen{v};
    std::vector<ir::Value> open{v};
    // What the registers written held before, where the write copies.
    std::vector<ir::Value> kept;
    bool whole = false;
    const auto also = [&](ir::Value w) {
        if (w == ir::kNone) return false;
        if (seen.insert(w).second) open.push_back(w);
        return true;
    };
    const auto step = [&](ir::Value w) -> bool {
        const auto it = defs.find(w);
        if (it == defs.end()) return compute && starts.contains(w);
        const Def& d = it->second;
        const ir::Block& block = p.blocks[d.block];
        if (d.phi) {
            for (const ir::Value a : block.phis[d.inst].args)
                if (a != ir::kNone) also(a);
            return true;
        }
        const ir::Inst& in = block.insts[d.inst];
        const auto& f = in.fields;
        if (counts(in.name)) return whole = true;
        size_t sources = 0;
        if (passes(in.name, sources)) {
            if (is_vector(f.dst))
                if (const ir::Value old = in.read(ir::V(f.dst.a)); old != ir::kNone) kept.push_back(old);
            // What bits cut out by a run of ones are of is a mask, whoever made it.
            const bool cut = one_of(in.name, {"v_and_b32", "s_and_b32", "v_and_or_b32"}) && f.list_len >= 2 &&
                             (run_of_ones(in, f.list[0], 3) || run_of_ones(in, f.list[1], 3));
            if (cut) whole = true;
            for (size_t k = cut ? 2 : 0; k < std::min<size_t>(f.list_len, sources); ++k) {
                const auto& o = f.list[k];
                if (is_const(o) || is_literal(o)) continue;
                if (is_vector(o)) {
                    if (!also(in.read(ir::V(o.a)))) return false;
                } else if (is_scalar(o)) {
                    if (o.a == NULL_) continue;
                    if (!also(in.read(ir::S(o.a)))) return false;
                } else {
                    return false;
                }
            }
            return true;
        }
        // An array in registers, reached by an index. A read names every
        // register from the array's first up, past its end too: the first
        // speaks for all, an array being of one kind. A write leaves its
        // source in one of them and the others as they were.
        if (in.name == "v_movrels_b32") return f.list_len && is_vector(f.list[0]) && also(in.read(ir::V(f.list[0].a)));
        if (in.name == "v_movreld_b32") {
            for (const auto& [reg, w2] : in.writes)
                if (w2 == w) also(in.read(reg));
            if (!f.list_len) return false;
            const auto& o = f.list[0];
            if (is_const(o) || is_literal(o)) return true;
            if (is_vector(o)) return also(in.read(ir::V(o.a)));
            return is_scalar(o) && also(in.read(ir::S(o.a)));
        }
        if (f.form == VICIOUS_GFX10_F_DS && !f.gds && ir::starts(in.name, "ds_read")) {
            if (!is_vector(f.dst)) return false;
            uint32_t dword = 0;
            for (const auto& [reg, w2] : in.writes)
                if (w2 == w) dword = uint32_t(reg - ir::V(f.dst.a));
            uint32_t at;
            if (ir::starts(in.name, "ds_read2")) {
                const uint32_t dwords = ir::has(in.name, "_b64") ? 2 : 1;
                at = (dword < dwords ? f.offset0 : f.offset1) * stride(in.name) + dword % dwords * 4;
            } else if (one_of(in.name, {"ds_read_b32", "ds_read_b64", "ds_read_b96", "ds_read_b128"})) {
                at = (uint32_t(f.offset0) | uint32_t(f.offset1) << 8) + dword * 4;
            } else {
                return whole = true;  // bytes and halves, widened
            }
            const auto s = shared.find(at);
            if (s == shared.end() || !s->second.whole || s->second.other) return false;
            for (const ir::Value stored : s->second.stored)
                if (!also(stored)) return false;
            return whole = true;
        }
        return false;
    };
    bool all = true;
    while (all && !open.empty()) {
        const ir::Value w = open.back();
        open.pop_back();
        all = step(w);
        if (!all) {
            const auto it = defs.find(w);
            stopped_by = it == defs.end() ? "input" : it->second.phi ? "join" : p.blocks[it->second.block].insts[it->second.inst].name;
        }
    }
    known[v] = all && whole;
    // Constants alone, perhaps for some lanes only: the others hold what the
    // register held.
    if (all && !whole)
        for (const ir::Value old : kept)
            if (!seen.contains(old) && holds(old)) return known[v] = true;
    return all && whole;
}

}  // namespace vicious::shader::emit
