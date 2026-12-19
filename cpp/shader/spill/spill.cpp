// The spilled user-data table of a compute program (spill.h).
#include "shader/spill/spill.h"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace vicious::shader::spill {
namespace {

using ir::Value;
using native::NativeProgram;
using Site = std::pair<size_t, size_t>;
using Op = gfx10::Operand;

// The user-data index of the table's first dword.
constexpr uint32_t FIRST = 16;

bool has(const std::vector<Value>& set, Value v) { return std::find(set.begin(), set.end(), v) != set.end(); }
bool has(const std::vector<Site>& set, Site s) { return std::find(set.begin(), set.end(), s) != set.end(); }

// The entries no register holds, as (first user-data index, dwords), if
// `native` is a compute program whose table starts at index 16 and that has
// the two registers of its address.
std::optional<std::vector<std::pair<uint32_t, uint32_t>>> spilled(const NativeProgram& native) {
    const auto* cs = std::get_if<native::ComputeIo>(&native.io);
    if (!cs || native.stage != native::HwStage::Cs) return std::nullopt;
    const uint32_t registers = cs->user_sgprs();
    std::vector<std::pair<uint32_t, uint32_t>> out;
    for (const auto& e : native.layout)
        if (e.sgprs > 0 && uint32_t(e.user_data) >= registers) out.push_back({e.user_data, e.sgprs});
    // Only the one arrangement seen: the table starts at index 16.
    if (out.empty() || registers < 2) return std::nullopt;
    uint32_t lowest = out[0].first;
    for (const auto& e : out) lowest = std::min(lowest, e.first);
    if (lowest != FIRST) return std::nullopt;
    return out;
}

}  // namespace

ir::Program build(const NativeProgram& native) {
    const std::vector<uint8_t> code = native.patched_code();
    ir::Program p;
    ir::Error error;
    if (!ir::build(code.data(), code.size(), native.wave64, native.vgprs, p, error)) throw error;
    user_data(p, native);
    return p;
}

bool is_spilled(const NativeProgram& native) { return spilled(native).has_value(); }

size_t user_data(ir::Program& p, const NativeProgram& native) {
    const auto table = spilled(native);
    if (!table) return 0;
    const auto entry = [&](ir::Reg reg) {
        for (const auto& i : p.inputs)
            if (i.first == reg) return i.second;
        return ir::kNone;
    };
    const Value low = entry(ir::S(0)), high = entry(ir::S(1));
    if (low == ir::kNone || high == ir::kNone) return 0;

    // The pointer's halves: s0 and its copies, s1 & 0xff and its copies.
    std::vector<Value> lows{low};
    std::vector<Value> highs;
    std::vector<Value> raw_highs{high};
    // Instructions that only form the pointer: dropped when nothing reads
    // them any more.
    std::vector<Site> forming;
    for (;;) {
        bool changed = false;
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            const auto& block = p.blocks[b];
            for (size_t i = 0; i < block.insts.size(); ++i) {
                const ir::Inst& inst = block.insts[i];
                const auto& f = inst.fields;
                if (f.form != VICIOUS_GFX10_F_SOP || f.dst.kind != VICIOUS_GFX10_OP_SCALAR) continue;
                const Value out = inst.write(ir::S(f.dst.a));
                if (out == ir::kNone) continue;
                const auto read = [&](const Op& op) {
                    if (op.kind == VICIOUS_GFX10_OP_SCALAR && op.a != gfx10::kNull) return inst.read(ir::S(op.a));
                    return ir::kNone;
                };
                std::vector<Value>* found = nullptr;
                if (inst.name == "s_mov_b32" && f.list_len == 1) {
                    const Value v = read(f.list[0]);
                    if (v != ir::kNone) {
                        if (has(lows, v))
                            found = &lows;
                        else if (has(highs, v))
                            found = &highs;
                        else if (has(raw_highs, v))
                            found = &raw_highs;
                    }
                } else if (inst.name == "s_and_b32" && f.list_len == 2) {
                    const auto masked = [&](const Op& a, const Op& m) {
                        if (m.kind != VICIOUS_GFX10_OP_LITERAL || m.value != 0xff) return false;
                        const Value v = read(a);
                        return v != ir::kNone && has(raw_highs, v);
                    };
                    if (masked(f.list[0], f.list[1]) || masked(f.list[1], f.list[0])) found = &highs;
                }
                if (found && !has(*found, out)) {
                    found->push_back(out);
                    forming.push_back({b, i});
                    changed = true;
                }
            }
        }
        if (!changed) break;
    }
    if (highs.empty()) return 0;

    // Values some instruction or phi reads.
    std::unordered_set<Value> read_somewhere;
    for (const auto& block : p.blocks) {
        for (const auto& phi : block.phis) read_somewhere.insert(phi.args.begin(), phi.args.end());
        for (const auto& inst : block.insts)
            for (const auto& r : inst.reads) read_somewhere.insert(r.second);
    }
    Value next = 0;
    for (const auto& i : p.inputs) next = std::max(next, i.second + 1);
    for (const auto& block : p.blocks) {
        for (const auto& phi : block.phis) next = std::max(next, phi.value + 1);
        for (const auto& inst : block.insts)
            for (const auto& w : inst.writes) next = std::max(next, w.second + 1);
    }

    // Each load through the pointer: its dwords become entry values.
    std::unordered_map<Value, Value> replaced;
    std::vector<Site> gone;
    std::vector<ir::RegValue> inputs = p.inputs;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const auto& block = p.blocks[b];
        for (size_t i = 0; i < block.insts.size(); ++i) {
            const ir::Inst& inst = block.insts[i];
            const auto& f = inst.fields;
            if (f.form != VICIOUS_GFX10_F_SMEM || f.data.kind != VICIOUS_GFX10_OP_SCALAR ||
                f.base.kind != VICIOUS_GFX10_OP_SCALAR)
                continue;
            const uint8_t first = f.data.a, base = f.base.a;
            const int32_t offset = f.offset;
            const bool soffset_none = (f.soffset.kind == VICIOUS_GFX10_OP_SCALAR && f.soffset.a == gfx10::kNull) ||
                                      (f.soffset.kind == VICIOUS_GFX10_OP_CONST && f.soffset.a == 128);
            if (!inst.name.starts_with("s_load_dword") || !soffset_none || offset < 0 || offset % 4 != 0) continue;
            const Value bl = inst.read(ir::S(base));
            if (bl == ir::kNone || !has(lows, bl)) continue;
            const Value bh = inst.read(ir::S(base + 1u));
            if (bh == ir::kNone || !has(highs, bh)) continue;
            std::vector<ir::RegValue> dwords;
            bool keep = false;
            for (const auto& [reg, v] : inst.writes) {
                if (!ir::is_s(reg)) {
                    keep = true;
                    break;
                }
                const uint8_t code = ir::number(reg);
                if (code < first) {
                    keep = true;
                    break;
                }
                const uint32_t index = FIRST + uint32_t(offset) / 4 + uint32_t(code - first);
                bool declared = false;
                for (const auto& [at, n] : *table) declared = declared || (index >= at && index < at + n);
                if (!declared) {
                    if (read_somewhere.contains(v)) {
                        keep = true;
                        break;
                    }
                    continue;
                }
                // SGPR codes end at 105; no root signature reaches there.
                if (index > 105) {
                    keep = true;
                    break;
                }
                dwords.push_back({ir::S(index), v});
            }
            if (keep) continue;
            for (const auto& [reg, v] : dwords) {
                Value value = ir::kNone;
                for (const auto& e : inputs)
                    if (e.first == reg) {
                        value = e.second;
                        break;
                    }
                if (value == ir::kNone) {
                    value = next++;
                    inputs.push_back({reg, value});
                }
                replaced[v] = value;
            }
            gone.push_back({b, i});
        }
    }
    if (gone.empty()) return 0;
    p.inputs = inputs;
    const auto renamed = [&](Value& v) {
        if (const auto it = replaced.find(v); it != replaced.end()) v = it->second;
    };
    for (auto& block : p.blocks) {
        for (auto& phi : block.phis)
            for (auto& a : phi.args) renamed(a);
        for (auto& inst : block.insts)
            for (auto& r : inst.reads) renamed(r.second);
    }
    // The loads go, then what only formed the pointer (last first, so a copy
    // goes before what it copied).
    std::vector<Site> drop = gone;
    for (;;) {
        std::unordered_set<Value> used;
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            const auto& block = p.blocks[b];
            for (const auto& phi : block.phis) used.insert(phi.args.begin(), phi.args.end());
            for (size_t i = 0; i < block.insts.size(); ++i)
                if (!has(drop, Site{b, i}))
                    for (const auto& r : block.insts[i].reads) used.insert(r.second);
        }
        const size_t before = drop.size();
        for (const Site site : forming) {
            const ir::Inst& inst = p.blocks[site.first].insts[site.second];
            if (has(drop, site)) continue;
            bool unread = true;
            for (const auto& w : inst.writes) unread = unread && !used.contains(w.second);
            if (unread) drop.push_back(site);
        }
        if (drop.size() == before) break;
    }
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        auto& insts = p.blocks[b].insts;
        std::vector<ir::Inst> kept;
        kept.reserve(insts.size());
        for (size_t i = 0; i < insts.size(); ++i)
            if (!has(drop, Site{b, i})) kept.push_back(std::move(insts[i]));
        insts = std::move(kept);
    }
    // The pointer's registers are no inputs once nothing reads them.
    std::unordered_set<Value> read;
    for (const auto& block : p.blocks) {
        for (const auto& phi : block.phis) read.insert(phi.args.begin(), phi.args.end());
        for (const auto& inst : block.insts)
            for (const auto& r : inst.reads) read.insert(r.second);
    }
    std::erase_if(p.inputs, [&](const ir::RegValue& e) {
        return (e.first == ir::S(0) || e.first == ir::S(1)) && !read.contains(e.second);
    });
    return gone.size();
}

}  // namespace vicious::shader::spill
